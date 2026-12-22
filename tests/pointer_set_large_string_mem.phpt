--TEST--
fastjson_pointer_set: a large untouched string with an early escape does not reserve its worst-case size
--EXTENSIONS--
fastjson
--FILE--
<?php
/* The é near the start needs an escape, so a one-pass write would reserve six
 * bytes for each of the 4 MiB after it. */
$size = 4 * 1024 * 1024;
$json = '{"s":"' . "\u{e9}" . str_repeat('a', $size) . '","n":1}';
$before = memory_get_usage();
$out = fastjson_pointer_set($json, '/n', 2);
$used = memory_get_peak_usage() - $before;
var_dump(strlen($out) === strlen($json) + 4);
var_dump(str_starts_with($out, '{"s":"\u00e9aaa'), str_ends_with($out, 'aaa","n":2}'));
var_dump($used < 7 * $size ?: $used);
?>
--EXPECT--
bool(true)
bool(true)
bool(true)
bool(true)
