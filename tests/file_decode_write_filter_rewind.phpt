--TEST--
fastjson_file_decode guards write-filter callbacks at both rewind and close
--EXTENSIONS--
fastjson
--INI--
display_errors=1
log_errors=0
html_errors=0
--FILE--
<?php
class RewindDecodeFilter extends php_user_filter {
    public static $events = [];
    public static $throwPhase;
    public static $releaseStream = false;
    public static $releasedStreamId;

    public function filter($in, $out, &$consumed, $closing): int {
        $phase = $closing ? 'flush' : 'rewind';
        self::$events[] = $phase;
        fastjson_encode(INF);
        if (self::$throwPhase === $phase) {
            throw new RuntimeException($phase);
        }
        if (!$closing && self::$releaseStream) {
            // Older PHP versions bypass NO_FCLOSE for pclose(); newer ones
            // refuse with a version-specific warning. Keep the same probe.
            self::$releasedStreamId = get_resource_id($this->stream);
            pclose($this->stream);
            self::$events[] = 'released';
        }
        while ($bucket = stream_bucket_make_writeable($in)) {
            $consumed += $bucket->datalen;
            stream_bucket_append($out, $bucket);
        }
        return PSFS_PASS_ON;
    }

    public function onClose(): void {
        self::$events[] = 'close';
    }
}
stream_filter_register('fjrewinddecode', RewindDecodeFilter::class);

function rewind_result($path, $flags, $warning = null) {
    fastjson_decode('null');
    $clear = fastjson_last_error_info();
    fastjson_decode("[\n!");
    $prior = fastjson_last_error_info();
    ob_start();
    try {
        $result = ['value', serialize(fastjson_file_decode($path, true, 512, $flags))];
    } catch (Throwable $e) {
        $result = [get_class($e), $e->getMessage()];
    } finally {
        $output = ob_get_clean();
    }
    $warningFunction = 'fastjson_file_decode';
    if (RewindDecodeFilter::$releaseStream) {
        // php-src added the NO_FCLOSE check to pclose in 8.4.29, 8.5.14
        // and 8.6.1; the 8.4 wording includes the actual resource ID.
        $warningFunction = 'pclose';
        if (PHP_VERSION_ID >= 80429 && PHP_VERSION_ID < 80500) {
            $warning = RewindDecodeFilter::$releasedStreamId . ' is not a valid stream resource';
        } elseif ((PHP_VERSION_ID >= 80514 && PHP_VERSION_ID < 80600)
            || PHP_VERSION_ID >= 80601) {
            $warning = 'cannot close the provided stream, as it must not be manually closed';
        }
    }
    $pattern = $warning === null ? '\A\z' : '\A\r?\nWarning: '
        . preg_quote($warningFunction, '~') . '\(\): ' . preg_quote($warning, '~')
        . ' in ' . preg_quote(__FILE__, '~') . ' on line [0-9]+\r?\n\z';
    if (!preg_match('~' . $pattern . '~', $output)) {
        echo "FAIL unexpected warning output\n";
        var_dump($warning, $output);
    }
    return [$result, fastjson_last_error_info(), $flags ? $prior : $clear];
}

$file = tempnam(sys_get_temp_dir(), 'fjrewind');
try {
    $filtered = 'php://filter/write=fjrewinddecode/resource=' . $file;
    // Both parse failure and numeric overflow take the INSITU retry path.
    foreach (['null', '!', '[1e309]'] as $payload) {
        file_put_contents($file, $payload);
        foreach ([0, JSON_THROW_ON_ERROR] as $flags) {
            $plain = rewind_result($file, $flags);
            RewindDecodeFilter::$throwPhase = null;
            RewindDecodeFilter::$events = [];
            $actual = rewind_result($filtered, $flags);
            $events = $payload === 'null' ? ['flush', 'close'] : ['rewind', 'flush', 'close'];
            if ($actual !== $plain || RewindDecodeFilter::$events !== $events) {
                echo "FAIL normal $payload $flags\n";
                var_dump($actual, RewindDecodeFilter::$events);
            }
            if ($payload !== 'null') {
                RewindDecodeFilter::$releaseStream = true;
                RewindDecodeFilter::$events = [];
                $actual = rewind_result($filtered, $flags);
                if ($actual !== $plain
                    || RewindDecodeFilter::$events !== ['rewind', 'released', 'flush', 'close']) {
                    echo "FAIL rewind release $payload $flags\n";
                    var_dump($actual, RewindDecodeFilter::$events);
                }
                RewindDecodeFilter::$releaseStream = false;
            }
            // A valid document closes directly. Failed INSITU parsing also
            // flushes during rewind, then closes during the buffered retry.
            foreach ($payload === 'null' ? ['flush'] : ['rewind', 'flush'] as $phase) {
                RewindDecodeFilter::$throwPhase = $phase;
                RewindDecodeFilter::$events = [];
                // Verify the warning if this PHP version issues one.
                $warning = $phase === 'rewind'
                    ? (PHP_VERSION_ID < 80200 ? 'Failed to call filter function'
                        : (PHP_VERSION_ID >= 80600 ? 'Stream filter seeking for user-filter failed' : null))
                    : null;
                $result = rewind_result($filtered, $flags, $warning);
                if ($result[0] !== ['RuntimeException', $phase] || $result[1] !== $result[2]
                    || !in_array($phase, RewindDecodeFilter::$events, true)) {
                    echo "FAIL exception $payload $flags $phase\n";
                    var_dump($result, RewindDecodeFilter::$events);
                }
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
