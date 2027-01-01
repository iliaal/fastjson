--TEST--
fastjson_file_encode restores outer error info when wrappers and write filters bail out
--EXTENSIONS--
fastjson
--SKIPIF--
<?php
if (!function_exists('proc_open')) die('skip proc_open unavailable');
if (getenv('TEST_PHP_EXTRA_ARGS') === false) die('skip needs run-tests.php child arguments');
?>
--FILE--
<?php
$command = escapeshellarg(PHP_BINARY) . ' ' . getenv('TEST_PHP_EXTRA_ARGS')
    . ' -d display_errors=0 -d log_errors=0 '
    . escapeshellarg(__DIR__ . '/file_encode_callback_state.inc');
foreach (['open', 'write', 'flush', 'close', 'filter-create', 'filter-write', 'filter-close', 'filter-destroy'] as $phase) {
    foreach (['fatal', 'return'] as $action) {
        foreach ([0, JSON_THROW_ON_ERROR, JSON_PARTIAL_OUTPUT_ON_ERROR,
                  JSON_THROW_ON_ERROR | JSON_PARTIAL_OUTPUT_ON_ERROR] as $flags) {
            $process = proc_open("$command $phase $action $flags", [1 => ['pipe', 'w'], 2 => ['redirect', 1]], $pipes);
            $output = stream_get_contents($pipes[1]);
            fclose($pipes[1]);
            $status = proc_close($process);
            $cleanup = $action === 'fatal' && in_array($phase, ['write', 'flush', 'filter-write'], true)
                ? 'OK' : 'NA';
            $expected = ($action === 'return' ? "returned OK\n" : '')
                . "state=OK; cleanup=$cleanup; hit=yes";
            if ($status !== ($action === 'fatal' ? 255 : 0)
                || str_replace("\r\n", "\n", trim($output)) !== $expected) {
                echo "$phase $action $flags ($status): $output\n";
            }
        }
    }
}
echo "done\n";
?>
--EXPECT--
done
