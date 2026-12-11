--TEST--
fastjson_merge_patch keeps indexed result order and replacement semantics
--EXTENSIONS--
fastjson
--FILE--
<?php
$target = [];
$changes = [];
$expected = [];
for ($i = 0; $i < 27; $i++) {
    $key = "sku-$i";
    $target[$key] = $i;
    if ($i % 3 === 1) {
        $changes[$key] = null;
        continue;
    }
    if ($i % 3 === 2) {
        $changes[$key] = $i + 100;
    }
    $expected[$key] = $changes[$key] ?? $i;
}
$changes['absent'] = null;
$changes['new'] = 200;
$expected['new'] = 200;
$encoded = json_encode($target, JSON_THROW_ON_ERROR);
$edit = json_encode($changes, JSON_THROW_ON_ERROR);
$clear = json_encode(array_fill_keys(array_keys($target), null), JSON_THROW_ON_ERROR);
var_dump(fastjson_merge_patch($encoded, $edit, true) === $expected);
var_dump((array) fastjson_merge_patch($encoded, $edit, false) === $expected);
var_dump(fastjson_merge_patch($encoded, $clear, true) === []);
var_dump(fastjson_encode(fastjson_merge_patch($encoded, $clear, false)) === '{}');

$duplicates = '{"record":{"a":1,"b":2,"a":3},"empty":{}}';
$replacement = '{"record":{"a":null,"new":4,"b":5,"a":6},"empty":{"missing":null}}';
var_dump(fastjson_encode(fastjson_merge_patch($duplicates, $replacement, false))
    === '{"record":{"a":6,"b":5,"new":4},"empty":{}}');
?>
--EXPECT--
bool(true)
bool(true)
bool(true)
bool(true)
bool(true)
