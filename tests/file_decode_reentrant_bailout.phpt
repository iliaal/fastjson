--TEST--
fastjson_file_decode restores error state on wrapper and filter callback bailout
--EXTENSIONS--
fastjson
--SKIPIF--
<?php
if (!is_readable('/proc/self/maps') || !function_exists('proc_open')) die('skip requires Linux procfs and proc_open');
?>
--FILE--
<?php
$module = null;
foreach (file('/proc/self/maps', FILE_IGNORE_NEW_LINES) as $mapping) {
    if (preg_match('~\s(/\S+/fastjson\.so)$~', $mapping, $match)) {
        $module = $match[1];
        break;
    }
}
if ($module === null) exit("FAIL: module not found\n");
$body = <<<'PHP'
class BailoutWrapper {
    public $context;
    private $done = false;
    function probe($phase) {
        if ($phase === $GLOBALS['phase']) {
            fastjson_encode(INF);
            trigger_error("callback bailout", E_USER_ERROR);
        }
    }
    function stream_open($path, $mode, $options, &$openedPath) { $this->probe('open'); return true; }
    function stream_read($count) { $this->probe('read'); if ($this->done) return ''; $this->done = true; return 'null'; }
    function stream_eof() { return $this->done; }
    function stream_close() { $this->probe('close'); }
}
stream_wrapper_register('fjstate', BailoutWrapper::class);
class BailoutFilter extends php_user_filter {
    function probe($phase) {
        if ($phase === $GLOBALS['phase']) {
            fastjson_encode(INF);
            trigger_error("callback bailout", E_USER_ERROR);
        }
    }
    function onCreate(): bool { $this->probe('open'); return true; }
    function filter($in, $out, &$consumed, $closing): int {
        while ($bucket = stream_bucket_make_writeable($in)) {
            $consumed += $bucket->datalen;
            stream_bucket_append($out, $bucket);
        }
        $this->probe('read');
        $this->probe($closing ? 'flush' : 'rewind');
        return PSFS_PASS_ON;
    }
    function onClose(): void { $this->probe('close'); }
}
stream_filter_register('fjbailoutfilter', BailoutFilter::class);
fastjson_decode('null');
$clear = fastjson_last_error_info();
fastjson_decode("[\n!");
$prior = fastjson_last_error_info();
register_shutdown_function(static function () use ($flags, $clear, $prior) {
    echo "shutdown=", fastjson_last_error_info() === ($flags ? $prior : $clear) ? "OK\n" : "FAIL\n";
});
fastjson_file_decode($path, null, 512, $flags);
echo "returned\n";
PHP;
$file = tempnam(sys_get_temp_dir(), 'fjbailout');
file_put_contents($file, 'null');
try {
    foreach (['fjstate://input', "php://filter/read=fjbailoutfilter/resource=$file",
        "php://filter/write=fjbailoutfilter/resource=$file"] as $path) {
        foreach (['open', 'read', 'close'] as $phase) {
            foreach ([0, JSON_THROW_ON_ERROR] as $flags) {
                $code = '$phase = ' . var_export($phase, true) . ';$flags = ' . $flags
                    . ';$path = ' . var_export($path, true) . ';' . $body;
                $process = proc_open([PHP_BINARY, '-n', '-d', "extension=$module", '-r', $code],
                    [1 => ['pipe', 'w'], 2 => ['pipe', 'w']], $pipes);
                $output = stream_get_contents($pipes[1]) . stream_get_contents($pipes[2]);
                fclose($pipes[1]);
                fclose($pipes[2]);
                $status = proc_close($process);
                echo $status === 255 && str_contains($output, "shutdown=OK\n")
                    && str_contains($output, "callback bailout") && !str_contains($output, "returned\n") ? "OK\n" : "FAIL $path $phase $flags\n$output";
            }
        }
    }
    $path = "php://filter/write=fjbailoutfilter/resource=$file";
    foreach (['!', '[1e309]'] as $payload) {
        file_put_contents($file, $payload);
        foreach (['rewind', 'flush', 'close'] as $phase) {
            foreach ([0, JSON_THROW_ON_ERROR] as $flags) {
                $code = '$phase = ' . var_export($phase, true) . ';$flags = ' . $flags
                    . ';$path = ' . var_export($path, true) . ';' . $body;
                $process = proc_open([PHP_BINARY, '-n', '-d', "extension=$module", '-r', $code],
                    [1 => ['pipe', 'w'], 2 => ['pipe', 'w']], $pipes);
                $output = stream_get_contents($pipes[1]) . stream_get_contents($pipes[2]);
                fclose($pipes[1]);
                fclose($pipes[2]);
                $status = proc_close($process);
                echo $status === 255 && str_contains($output, "shutdown=OK\n")
                    && str_contains($output, "callback bailout") && !str_contains($output, "returned\n")
                    ? "OK\n" : "FAIL $payload $phase $flags\n$output";
            }
        }
    }
} finally {
    unlink($file);
}
?>
--EXPECT--
OK
OK
OK
OK
OK
OK
OK
OK
OK
OK
OK
OK
OK
OK
OK
OK
OK
OK
OK
OK
OK
OK
OK
OK
OK
OK
OK
OK
OK
OK
