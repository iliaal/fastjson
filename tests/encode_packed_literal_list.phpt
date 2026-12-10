--TEST--
Fastjson encodes compact packed lists of null, true and false byte-for-byte
--EXTENSIONS--
fastjson
--FILE--
<?php
$literal = false;
$rows = [null, true, false, &$literal, [false, true, null], 23, '23', []];
foreach ([0, JSON_PRETTY_PRINT, JSON_FORCE_OBJECT, JSON_NUMERIC_CHECK] as $flags) {
    var_dump(fastjson_encode($rows, $flags) === json_encode($rows, $flags));
}

$literal = null;
var_dump(fastjson_encode($rows) === json_encode($rows));

$path = tempnam(sys_get_temp_dir(), 'fastjson-');
try {
    var_dump(fastjson_file_encode($path, $rows) && file_get_contents($path) === json_encode($rows));
} finally {
    unlink($path);
}
?>
--EXPECT--
bool(true)
bool(true)
bool(true)
bool(true)
bool(true)
bool(true)
