--TEST--
fastjson_pointer_set preserves the entry error on deferred OOM after a replacement callback
--EXTENSIONS--
fastjson
--SKIPIF--
<?php require __DIR__ . '/memory_limit_skipif.inc'; ?>
--FILE--
<?php
require __DIR__ . '/memory_limit_child.inc';

$setup = <<<'PHP'
class OOMReplacement implements JsonSerializable {
    public static bool $ran = false;
    public function __construct(private mixed $value) {}
    public function jsonSerialize(): mixed {
        fastjson_encode(INF);
        self::$ran = true;
        return $this->value;
    }
}
fastjson_decode('{"bad":]');
$old = fastjson_last_error_info();
register_shutdown_function(static function () use ($old) {
    echo OOMReplacement::$ran && fastjson_last_error_info() === $old
        ? "callback ran, state preserved\n" : "wrong state or callback skipped\n";
});
$flags = JSON_THROW_ON_ERROR | JSON_HEX_TAG;
PHP;

/* Encoding the callback's replacement fails, on both root and nested paths. */
memory_limit_child($setup . '$v = new OOMReplacement(str_repeat("\\x01", 1 << 20)); '
    . 'fastjson_pointer_set("{}", "", $v, 512, $flags);', 4, 'callback ran, state preserved');
memory_limit_child($setup . '$v = new OOMReplacement(str_repeat("\\x01", 1 << 20)); '
    . 'fastjson_pointer_set("{}", "/x", $v, 512, $flags);', 4, 'callback ran, state preserved');

/* Encoding the replacement succeeds, then expanding an untouched member in
 * the immutable writer fails. The old callback state must not leak either. */
memory_limit_child($setup . '$doc = "{\\"x\\":0,\\"other\\":\\"".str_repeat("<", 1 << 20)."\\"}"; '
    . '$v = new OOMReplacement(42); fastjson_pointer_set($doc, "/x", $v, 512, $flags);',
    8, 'callback ran, state preserved');
?>
--EXPECT--
OK
OK
OK
