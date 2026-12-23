--TEST--
fastjson_decode: records that repeat the previous record's member names
--EXTENSIONS--
fastjson
json
--SKIPIF--
<?php
if (getenv('USE_ZEND_ALLOC') === '0' && !getenv('USE_TRACKED_ALLOC')) {
    die('skip memory_get_usage() reads 0 without the Zend allocator');
}
?>
--FILE--
<?php
/* Every decoded member must be reachable by name, and adding a member to one
 * record must leave the others alone. */
function usable(mixed $value): bool
{
    if (!is_array($value) && !is_object($value)) {
        return true;
    }
    $before = serialize($value);
    foreach ((array) $value as $name => $member) {
        $found = is_array($value) ? array_key_exists($name, $value)
            : property_exists($value, (string) $name);
        if (!$found || !usable($member)) {
            return false;
        }
    }
    $copy = is_array($value) ? $value : clone $value;
    if (is_array($copy)) {
        $copy['added'] = 1;
    } else {
        $copy->added = 1;
    }
    return count((array) $copy) === count((array) $value) + 1
        && serialize($value) === $before;
}

$long = str_repeat('n', 100);
$cases = [
    'same names'         => '[{"a":1,"bc":"x"},{"a":2,"bc":"y"},{"a":3,"bc":null}]',
    'first missing'      => '[{"a":1,"bc":2,"d":3},{"bc":2,"d":3}]',
    'middle missing'     => '[{"a":1,"bc":2,"d":3},{"a":1,"d":3}]',
    'last missing'       => '[{"a":1,"bc":2,"d":3},{"a":1,"bc":2}]',
    'extra at the end'   => '[{"a":1,"bc":2},{"a":1,"bc":2,"d":3}]',
    'reordered'          => '[{"a":1,"bc":2,"d":3},{"a":1,"d":3,"bc":2}]',
    'same length names'  => '[{"ab":1,"cd":2},{"ab":1,"ce":2}]',
    'prefix names'       => '[{"ab":1,"cd":2},{"ab":1,"cde":2},{"ab":1,"cd":2}]',
    'repeated later'     => '[{"a":1,"bc":2},{"a":1,"bc":2,"a":3,"bc":4}]',
    'repeated earlier'   => '[{"a":1,"a":2,"bc":3},{"a":1,"a":2,"bc":3}]',
    'repeated after a mismatch' => '[{"a":1,"bc":2},{"bc":1,"a":2,"bc":3}]',
    'numeric names'      => '[{"a":1,"0":2,"7":3},{"a":1,"0":2,"7":3},{"0":1,"1":2},{"0":1,"1":2}]',
    'empty name'         => '[{"":1,"x":2},{"":1,"x":2}]',
    'empty records'      => '[{},{"a":1},{},{"a":1},[],{"a":1}]',
    'other items'        => '[{"a":1},5,"s",{"a":1},[1,2],{"a":1}]',
    'nested record'      => '[{"p":{"q":1,"r":2}},{"p":{"q":3,"r":4}},{"p":null},{"p":{"q":5}}]',
    'nested lists'       => '[{"l":[{"s":1,"t":2}]},{"l":[]},{"l":[{"s":3,"t":4},{"t":5}]},{"l":{"s":6}},{"l":[{"s":7}]},{"l":8},{"l":[{"s":9}]}]',
    'lists of lists'     => '[[{"s":1,"t":2}],[{"s":3,"t":4}],[[{"s":5}]]]',
    'long names'         => "[{\"$long\":1,\"b\":2},{\"$long\":3,\"b\":4}]",
    'NUL name'           => '[{"a":1},{"a":1,"\u0000b":2}]',
    'repeated NUL name'  => '[{"\u0000b":1},{"\u0000b":2}]',
    'malformed UTF-8'    => "[{\"a\xff\":1,\"b\":2},{\"a\":1,\"b\xff\":2},{\"a\xff\":3,\"b\":4,\"b\xff\":5}]",
];
$flags = [0, JSON_INVALID_UTF8_IGNORE, JSON_INVALID_UTF8_SUBSTITUTE];
$checked = 0;
foreach ($cases as $label => $json) {
    foreach ([false, true] as $assoc) {
        foreach ($flags as $flag) {
            foreach ([512, 3] as $depth) {
                $want = json_decode($json, $assoc, $depth, $flag);
                $wantError = json_last_error();
                $got = fastjson_decode($json, $assoc, $depth, $flag);
                $checked++;
                if (serialize($got) !== serialize($want)
                        || fastjson_last_error() !== $wantError
                        || !usable($got)) {
                    echo "FAIL: $label, assoc ", var_export($assoc, true),
                        ", flags $flag, depth $depth\n";
                }
            }
        }
    }
}
echo "checked $checked\n";

/* Number of member name strings a decoded list holds beyond $base's. */
function extra_names(string $json, string $base, bool $assoc): float
{
    $text = '"' . str_repeat('n', 100) . '"';
    $start = memory_get_usage();
    $name = fastjson_decode($text);
    $size = memory_get_usage() - $start;
    $used = [];
    foreach ([$base, $json] as $input) {
        $start = memory_get_usage();
        $decoded = fastjson_decode($input, $assoc);
        $used[] = memory_get_usage() - $start;
        unset($decoded);
    }
    return ($used[1] - $used[0]) / $size;
}

/* Eight records of three 100-byte names, plain and nested under one-byte
 * names. Repeating the previous record's names stores them once; starting
 * each record with another name stores all 24. These names are too long, and
 * the input too short, for the shared key table. */
$names = [str_repeat('x', 100), str_repeat('y', 100), str_repeat('z', 100)];
$repeated = $rotated = [];
for ($i = 0; $i < 8; $i++) {
    $repeated[] = array_fill_keys($names, 1);
    $rotated[] = array_fill_keys([$names[$i % 3], $names[($i + 1) % 3], $names[($i + 2) % 3]], 1);
}
$shapes = [
    'records' => fn($record) => $record,
    'nested records' => fn($record) => ['p' => $record],
    'nested lists' => fn($record) => ['l' => [$record]],
];
foreach ($shapes as $label => $shape) {
    foreach ([false, true] as $assoc) {
        echo $label, $assoc ? ', arrays: ' : ', objects: ', extra_names(
            json_encode(array_map($shape, $rotated)),
            json_encode(array_map($shape, $repeated)), $assoc), "\n";
    }
}
?>
--EXPECT--
checked 264
records, objects: 21
records, arrays: 21
nested records, objects: 21
nested records, arrays: 21
nested lists, objects: 21
nested lists, arrays: 21
