--TEST--
fastjson_file_decode preserves the outer error when a reentrant stream read queues memory_limit
--EXTENSIONS--
fastjson
--SKIPIF--
<?php require __DIR__ . '/memory_limit_skipif.inc'; ?>
--FILE--
<?php
require __DIR__ . '/memory_limit_child.inc';

$prefix = <<<'PHP'
class ReentrantRead {
    public $context;
    public static $reads = 0;
    private $pos = 0;
    function stream_open($path, $mode, $options, &$openedPath) { return true; }
    function stream_eof() { return $this->pos >= 16777216; }
    function stream_read($count) {
        fastjson_decode("[");
        if (fastjson_last_error() === JSON_ERROR_SYNTAX) {
            ++self::$reads;
        }
        $this->pos += $count;
        return str_repeat("a", $count);
    }
}
stream_wrapper_register("fjreentry", ReentrantRead::class);
fastjson_decode("null");
$clear = fastjson_last_error_info();
fastjson_decode("[\n!");
$prior = fastjson_last_error_info();
register_shutdown_function(static function () use ($flags, $clear, $prior) {
    echo "shutdown outer state=", ReentrantRead::$reads > 0
        && fastjson_last_error_info() === ($flags ? $prior : $clear) ? "OK\n" : "FAIL\n";
});
PHP;

foreach ([0, JSON_THROW_ON_ERROR] as $flags) {
    foreach (['fjreentry://input', 'php://filter/read=string.toupper/resource=fjreentry://input'] as $path) {
        $code = '$flags = ' . $flags . ';' . $prefix
            . 'fastjson_file_decode(' . var_export($path, true) . ', null, 512, $flags);';
        memory_limit_child($code, 4, 'shutdown outer state=OK');
    }
}
?>
--EXPECT--
OK
OK
OK
OK
