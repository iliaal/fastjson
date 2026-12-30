--TEST--
fastjson_file_decode keeps the outer error contract across wrapper and filter callbacks
--EXTENSIONS--
fastjson
--FILE--
<?php
class StatefulWrapper {
    public $context;
    public static $phase;
    public static $outcome;
    private $done = false;

    private function reenter($phase) {
        if (self::$phase === $phase) {
            fastjson_encode(INF);
            if (self::$outcome === 'throw') {
                throw new RuntimeException($phase);
            }
        }
    }

    function stream_open($path, $mode, $options, &$openedPath) {
        $this->reenter('open');
        return !(self::$phase === 'open' && self::$outcome === 'fail');
    }

    function stream_read($count) {
        if ($this->done) return "";
        $this->reenter('read');
        if (self::$phase === 'read' && self::$outcome === 'fail') return false;
        $this->done = true;
        return self::$outcome === 'syntax' ? '!' : 'null';
    }
    function stream_eof() { $this->reenter('eof'); return $this->done; }
    function stream_close() { $this->reenter('close'); }
}
stream_wrapper_register('fjstate', StatefulWrapper::class);

function result($path, $flags) {
    fastjson_decode("null");
    $clear = fastjson_last_error_info();
    fastjson_decode("[\n!");
    $prior = fastjson_last_error_info();
    $expected = $flags ? $prior : $clear;
    try {
        fastjson_file_decode($path, null, 512, $flags);
        if (StatefulWrapper::$outcome === 'throw') return false;
        if (StatefulWrapper::$outcome === 'fail') {
            return fastjson_last_error() === JSON_ERROR_SYNTAX
                && str_starts_with(fastjson_last_error_msg(), 'Failed to ');
        }
        if (StatefulWrapper::$outcome === 'syntax' && !$flags) {
            return fastjson_last_error() === JSON_ERROR_SYNTAX
                && fastjson_last_error_info()['pos'] === 0;
        }
    } catch (RuntimeException $e) {
        if (StatefulWrapper::$outcome !== 'throw' || $e->getMessage() !== StatefulWrapper::$phase) return false;
    } catch (JsonException $e) {
        if (!$flags || StatefulWrapper::$outcome !== 'syntax') return false;
    }
    return fastjson_last_error_info() === $expected;
}
foreach ([0, JSON_THROW_ON_ERROR] as $flags) {
    foreach (['open', 'read', 'eof', 'close'] as $phase) {
        StatefulWrapper::$phase = $phase;
        foreach (['valid', 'syntax', 'throw'] as $outcome) {
            StatefulWrapper::$outcome = $outcome;
            if (!result('fjstate://input', $flags)) echo "FAIL $flags $phase $outcome\n";
        }
    }
    foreach (['open', 'read'] as $phase) {
        StatefulWrapper::$phase = $phase;
        StatefulWrapper::$outcome = 'fail';
        if (!result('fjstate://input', $flags)) echo "FAIL $flags $phase fail\n";
    }
}
stream_wrapper_unregister('fjstate');

class StatefulFilter extends php_user_filter {
    function onCreate(): bool { fastjson_encode(INF); return true; }
    function filter($in, $out, &$consumed, $closing): int {
        while ($bucket = stream_bucket_make_writeable($in)) {
            fastjson_encode(INF);
            $consumed += $bucket->datalen;
            stream_bucket_append($out, $bucket);
        }
        return PSFS_PASS_ON;
    }
    function onClose(): void { fastjson_encode(INF); }
}
stream_filter_register('fjstatefilter', StatefulFilter::class);
$file = tempnam(sys_get_temp_dir(), 'fjstate');
try {
    foreach ([0, JSON_THROW_ON_ERROR] as $flags) {
        foreach (['valid' => 'null', 'syntax' => '!'] as $outcome => $payload) {
            StatefulWrapper::$outcome = $outcome;
            file_put_contents($file, $payload);
            if (!result('php://filter/read=fjstatefilter/resource=' . $file, $flags)) {
                echo "FAIL filter $flags $outcome\n";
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
