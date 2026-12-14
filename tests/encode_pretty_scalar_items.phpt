--TEST--
fastjson_encode: pretty-printed scalar items match ext/json
--EXTENSIONS--
fastjson
--FILE--
<?php
$x = 7;
$hashList = ['drop' => 0];
unset($hashList['drop']);
$hashList[] = 1;
$hashList[] = null;
$cases = [
    'packed list' => [0, -1, 42, PHP_INT_MAX, PHP_INT_MIN, null, true, false],
    'map' => ['a' => 1, 'b' => null, 'c' => true, 'd' => false, 'e' => -5],
    'int keys' => [3 => 1, 1 => false, 2 => null],
    'packed with hole' => [1 => true, 2 => 0],
    'hash list' => $hashList,
    'reference' => ['r' => &$x, 'list' => [&$x, 1]],
    'mixed' => ['n' => 1, 's' => 'str', 'f' => 1.5, 'nested' => [1, [2, null], ['k' => false]]],
];
foreach ($cases as $name => $value) {
    foreach ([JSON_PRETTY_PRINT, JSON_PRETTY_PRINT | JSON_FORCE_OBJECT] as $flags) {
        $expected = json_encode($value, $flags);
        $actual = fastjson_encode($value, $flags);
        echo $name, ' ', $flags, ': ', $actual === $expected ? 'ok' : "MISMATCH\n$expected\n$actual", "\n";
    }
}
echo fastjson_encode(['a' => 1, 'b' => [true, null]], JSON_PRETTY_PRINT), "\n";
var_dump(fastjson_encode([1, null, INF, false], JSON_PRETTY_PRINT | JSON_PARTIAL_OUTPUT_ON_ERROR));
var_dump(fastjson_encode(['a' => 1, 'b' => INF, 'c' => true], JSON_PRETTY_PRINT), fastjson_last_error_msg());
?>
--EXPECT--
packed list 128: ok
packed list 144: ok
map 128: ok
map 144: ok
int keys 128: ok
int keys 144: ok
packed with hole 128: ok
packed with hole 144: ok
hash list 128: ok
hash list 144: ok
reference 128: ok
reference 144: ok
mixed 128: ok
mixed 144: ok
{
    "a": 1,
    "b": [
        true,
        null
    ]
}
string(37) "[
    1,
    null,
    0,
    false
]"
bool(false)
string(34) "Inf and NaN cannot be JSON encoded"
