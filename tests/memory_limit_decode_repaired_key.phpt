--TEST--
Decoded repaired keys stop walking when scratch allocation returns NULL
--EXTENSIONS--
fastjson
--SKIPIF--
<?php require __DIR__ . '/memory_limit_skipif.inc'; ?>
--FILE--
<?php
require __DIR__ . '/memory_limit_child.inc';

/* The malformed key follows a real member so the partially populated
 * object/array needs cleanup. Repeat nested and root materialization. */
foreach ([false, true] as $nested) {
    foreach (['false', 'true'] as $assoc) {
        $setup = '$doc = "{\\"ok\\":1,\\"".str_repeat("\\xff", 1 << 20)."\\":2}";'
            . ($nested ? '$doc = "{\\"outer\\":".$doc."}";' : '')
            . '$flags = JSON_INVALID_UTF8_SUBSTITUTE | JSON_THROW_ON_ERROR;'
            . 'echo "ready\n";';
        memory_limit_child($setup . 'fastjson_decode($doc, ' . $assoc . ', 512, $flags);',
            8, 'ready');
        memory_limit_child($setup . 'fastjson_pointer_get($doc, '
            . ($nested ? '"/outer"' : '""') . ', ' . $assoc . ', 512, $flags);',
            8, 'ready');
        memory_limit_child($setup . '$f = tempnam(sys_get_temp_dir(), "fj-key-"); '
            . 'file_put_contents($f, $doc); unset($doc); '
            . 'register_shutdown_function(static function () use ($f) { unlink($f); }); '
            . 'fastjson_file_decode($f, ' . $assoc . ', 512, $flags);', 8, 'ready');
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
OK
OK
OK
OK
OK
OK
