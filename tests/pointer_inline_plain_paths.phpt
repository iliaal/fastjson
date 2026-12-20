--TEST--
Plain inline JSON Pointers preserve empty segments, depth checks, and escaped fallback
--EXTENSIONS--
fastjson
--FILE--
<?php
$doc = '{"routing":{"carrier":"UPS","route/west":"air","route~1west":"road","~hub":"east"},"":[{"":"empty"}]}';
foreach ([
    '/routing/carrier' => 'UPS',
    '/routing/route~1west' => 'air',
    '/routing/~0hub' => 'east',
    '//0/' => 'empty',
] as $path => $expected) {
    $changed = fastjson_pointer_set($doc, $path, 'updated');
    var_dump(fastjson_pointer_get($doc, $path) === $expected
        && fastjson_pointer_exists($doc, $path)
        && fastjson_pointer_get($changed, $path) === 'updated');
}
var_dump(fastjson_pointer_get($doc, '/routing/carrier', depth: 2) === null
    && fastjson_last_error() === JSON_ERROR_DEPTH);
var_dump(!fastjson_pointer_exists($doc, '/routing/~2hub')
    && fastjson_last_error() === JSON_ERROR_NONE);
var_dump(fastjson_pointer_get($doc, '', true) === json_decode($doc, true));

foreach ([16, 17] as $count) {
    $keys = array_map(static fn (int $i): string => "area-$i", range(1, $count));
    $path = '/' . implode('/', $keys);
    $value = 'stored';
    foreach (array_reverse($keys) as $key) {
        $value = [$key => $value];
    }
    $doc = json_encode($value);
    $changed = fastjson_pointer_set($doc, $path, 'changed');
    var_dump(fastjson_pointer_get($doc, $path) === 'stored'
        && fastjson_pointer_exists($doc, $path)
        && fastjson_pointer_get($changed, $path) === 'changed');
}
?>
--EXPECT--
bool(true)
bool(true)
bool(true)
bool(true)
bool(true)
bool(true)
bool(true)
bool(true)
bool(true)
