--TEST--
Fastjson ends with the memory-limit fatal error when the 6x tail reserve of a string with late escapes crosses memory_limit
--EXTENSIONS--
fastjson
--SKIPIF--
<?php require __DIR__ . '/memory_limit_skipif.inc'; ?>
--FILE--
<?php
require __DIR__ . '/memory_limit_child.inc';

/* A 7 MiB string of clean ASCII whose escapes fill its last eighth takes the
 * sized writer's prefix-plus-tail path: it reserves the prefix plus 6 bytes per
 * tail byte and 16 spare, about 11.4 MiB, in one allocation. With 50 MiB held
 * first, that reserve crosses the 64M limit for each entry point. */
$setup = '$len = 7 << 20; $tail = intdiv($len, 8) - 1;'
    . ' $s = str_repeat("a", $len - $tail) . str_repeat("\"", $tail);'
    . ' $fill = str_repeat("x", 50 << 20);';
foreach ([
    'fastjson_encode([$s]);',
    'fastjson_pointer_set(\'{"v":0}\', "/v", $s);',
    'fastjson_file_encode(sys_get_temp_dir() . "/fastjson_escape_blocks_" . getmypid() . ".json", [$s]);',
] as $call) {
    memory_limit_child($setup . ' try { ' . $call . ' } catch (Throwable $e) { echo "caught\n"; }');
}
?>
--EXPECT--
OK
OK
OK
