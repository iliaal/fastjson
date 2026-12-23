--TEST--
The scan after a hard encode error holds a lazy object that its initializer detaches
--EXTENSIONS--
fastjson
--SKIPIF--
<?php if (PHP_VERSION_ID < 80400) die('skip lazy objects need PHP 8.4'); ?>
--FILE--
<?php
final class LazyTarget { public int $a = 1; }

foreach (['json_encode', 'fastjson_encode'] as $encode) {
    $ref = null;
    $ref = (new ReflectionClass(LazyTarget::class))->newLazyGhost(
        function () use (&$ref): void { $ref = null; });
    $value = [INF, &$ref];
    var_dump($encode($value), $ref);
}
var_dump(fastjson_last_error() === FASTJSON_ERROR_INF_OR_NAN);
?>
--EXPECT--
bool(false)
NULL
bool(false)
NULL
bool(true)
