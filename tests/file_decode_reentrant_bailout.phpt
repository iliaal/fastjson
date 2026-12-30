--TEST--
fastjson_file_decode restores error state on wrapper callback bailout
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
            trigger_error("wrapper bailout", E_USER_ERROR);
        }
    }
    function stream_open($path, $mode, $options, &$openedPath) { $this->probe('open'); return true; }
    function stream_read($count) { $this->probe('read'); if ($this->done) return ''; $this->done = true; return 'null'; }
    function stream_eof() { return $this->done; }
    function stream_close() { $this->probe('close'); }
}
stream_wrapper_register('fjstate', BailoutWrapper::class);
fastjson_decode('null');
$clear = fastjson_last_error_info();
fastjson_decode("[\n!");
$prior = fastjson_last_error_info();
register_shutdown_function(static function () use ($flags, $clear, $prior) {
    echo "shutdown=", fastjson_last_error_info() === ($flags ? $prior : $clear) ? "OK\n" : "FAIL\n";
});
fastjson_file_decode("fjstate://input", null, 512, $flags);
echo "returned\n";
PHP;
foreach (['open', 'read', 'close'] as $phase) {
    foreach ([0, JSON_THROW_ON_ERROR] as $flags) {
        $code = '$phase = ' . var_export($phase, true) . ';$flags = ' . $flags . ';' . $body;
        $process = proc_open([PHP_BINARY, '-n', '-d', "extension=$module", '-r', $code],
            [1 => ['pipe', 'w'], 2 => ['pipe', 'w']], $pipes);
        $output = stream_get_contents($pipes[1]) . stream_get_contents($pipes[2]);
        fclose($pipes[1]);
        fclose($pipes[2]);
        $status = proc_close($process);
        echo $status === 255 && str_contains($output, "shutdown=OK\n")
            && str_contains($output, "wrapper bailout") && !str_contains($output, "returned\n") ? "OK\n" : "FAIL $phase $flags\n$output";
    }
}
?>
--EXPECT--
OK
OK
OK
OK
OK
OK
