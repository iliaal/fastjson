--TEST--
fastjson_file_decode isolates each read-side and write-side filter callback
--EXTENSIONS--
fastjson
--INI--
display_errors=1
log_errors=0
html_errors=0
--FILE--
<?php
class ReentrantDecodeFilter extends php_user_filter {
    public static $phase;
    public static $throws;
    public static $fails = false;
    public static $seen = [];

    private function reenter($phase) {
        if (self::$phase === $phase) {
            self::$seen[] = $phase;
            fastjson_encode(INF);
            if (self::$throws) throw new RuntimeException($phase);
        }
    }

    public function onCreate(): bool {
        $this->reenter('create');
        return !(self::$phase === 'create' && self::$fails);
    }

    public function filter($in, $out, &$consumed, $closing): int {
        while ($bucket = stream_bucket_make_writeable($in)) {
            $consumed += $bucket->datalen;
            stream_bucket_append($out, $bucket);
        }
        $this->reenter('filter');
        return self::$phase === 'filter' && self::$fails ? PSFS_ERR_FATAL : PSFS_PASS_ON;
    }

    public function onClose(): void { $this->reenter('close'); }
}
stream_filter_register('fjreentrantdecode', ReentrantDecodeFilter::class);

function capture($decode, $flags, $expectedWarnings = []) {
    fastjson_decode("null");
    $clear = fastjson_last_error_info();
    fastjson_decode("[\n!");
    $prior = fastjson_last_error_info();
    // PHP can report a warning while a callback exception is still pending,
    // when a user error handler cannot run. Capture the displayed output and
    // require exactly the expected warning(s); never ignore extra output.
    ob_start();
    try {
        $result = ['return', serialize($decode())];
    } catch (Throwable $e) {
        $result = [get_class($e), $e->getMessage()];
    } finally {
        $output = ob_get_clean();
    }
    $pattern = '\A';
    foreach ($expectedWarnings as $warning) {
        $pattern .= '\r?\nWarning: fastjson_file_decode\(\): ' . preg_quote($warning, '~')
            . ' in ' . preg_quote(__FILE__, '~') . ' on line [0-9]+\r?\n';
    }
    if (!preg_match('~' . $pattern . '\z~', $output)) {
        echo "FAIL unexpected warning output\n";
        var_dump($output, $expectedWarnings);
    }
    return [$result, fastjson_last_error_info(), $flags ? $prior : $clear];
}

$file = tempnam(sys_get_temp_dir(), 'fjrd');
try {
    foreach (['null', '{"ok":true}', '!', '[1e309]', '[[[]]]'] as $payload) {
        file_put_contents($file, $payload);
        foreach ([0, JSON_THROW_ON_ERROR] as $flags) {
            // The unfiltered input is a control for the normal parse outcome.
            $normal = capture(fn() => fastjson_file_decode($file, true, 2, $flags), $flags);
            foreach (['read', 'write'] as $direction) {
                $path = "php://filter/$direction=fjreentrantdecode/resource=$file";
                foreach (['create', 'filter', 'close'] as $phase) {
                    ReentrantDecodeFilter::$phase = $phase;
                    foreach ([false, true] as $throws) {
                        ReentrantDecodeFilter::$throws = $throws;
                        ReentrantDecodeFilter::$seen = [];
                        // PHP 8.1 closes a write-filtered stream after onCreate
                        // throws and warns when its pending exception prevents
                        // the write-filter flush. PHP 8.2+ no longer warns.
                        $warnings = [];
                        if ($direction === 'write' && $throws) {
                            $duringRewind = $phase === 'filter' && in_array($payload, ['!', '[1e309]'], true);
                            // A rewind exception also prevents the final PHP 8.1
                            // flush. PHP 8.6 reports the failed seek flush.
                            if (PHP_VERSION_ID < 80200 && ($phase === 'create' || $duringRewind)) {
                                $warnings = ['Failed to call filter function'];
                            } elseif (PHP_VERSION_ID >= 80600 && $duringRewind) {
                                $warnings = ['Stream filter seeking for user-filter failed'];
                            }
                        }
                        $actual = capture(fn() => fastjson_file_decode($path, true, 2, $flags), $flags, $warnings);
                        $expected = $throws
                            ? [['RuntimeException', $phase], $actual[2], $actual[2]]
                            : $normal;
                        if ($actual !== $expected || !in_array($phase, ReentrantDecodeFilter::$seen, true)) {
                            echo "FAIL $direction $phase $throws $flags $payload\n";
                            var_dump($actual, $expected, ReentrantDecodeFilter::$seen);
                        }
                    }
                }
                ReentrantDecodeFilter::$throws = false;
                ReentrantDecodeFilter::$fails = true;
                foreach (['create', 'filter'] as $phase) {
                    ReentrantDecodeFilter::$phase = $phase;
                    ReentrantDecodeFilter::$seen = [];
                    // PHP warns when onCreate refuses the filter, then reads
                    // the underlying file. A read-filter failure is an I/O
                    // error; an empty write-filter flush leaves the read intact.
                    $warnings = $phase === 'create' ? [
                        'Unable to create or locate filter "fjreentrantdecode"',
                        'Unable to create filter (fjreentrantdecode)',
                    ] : [];
                    $actual = capture(fn() => fastjson_file_decode($path, true, 2, $flags), $flags, $warnings);
                    $expected = $direction === 'read' && $phase === 'filter'
                        ? [['return', 'N;'], ['code' => JSON_ERROR_SYNTAX, 'msg' => 'Failed to read file',
                            'pos' => -1, 'line' => 0, 'col' => 0], $actual[2]]
                        : $normal;
                    if ($actual !== $expected || !in_array($phase, ReentrantDecodeFilter::$seen, true)) {
                        echo "FAIL refusal $direction $phase $flags $payload\n";
                        var_dump($actual, $expected, ReentrantDecodeFilter::$seen);
                    }
                }
                ReentrantDecodeFilter::$fails = false;
            }
        }
    }
} finally {
    unlink($file);
}
echo "OK\n";
?>
--EXPECT--
OK
