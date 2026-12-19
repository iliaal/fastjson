--TEST--
Decode reports a depth error inside a NUL-prefixed property's value before the invalid property name, as json_decode() does
--EXTENSIONS--
fastjson
--FILE--
<?php

$rows = [
    // json, depth
    ['{"\u0000a":[[1]]}', 3],
    ['{"\u0000a":[[1]]}', 4],
    ['{"\u0000a":[[1]]}', 5],
    ['{"\u0000a":{"b":{"c":1}}}', 3],
    ['{"\u0000a":{"b":{"c":1}}}', 4],
    ['{"x":{"\u0000a":[[[1]]]}}', 5],
    ['{"x":{"\u0000a":[[[1]]]}}', 6],
    ['{"\u0000a":{"\u0000b":[1]}}', 3],
    ['{"\u0000a":{"\u0000b":[1]}}', 4],
    ['{"\u0000a":[]}', 2],
    ['{"\u0000a":[]}', 3],
    ['{"\u0000a":1}', 1],
    ['{"\u0000a":1}', 2],
    // an earlier member's bad name wins over a later member's depth
    ['{"\u0000a":1,"b":[[1]]}', 3],
    // an earlier member's depth wins over a later member's bad name
    ['{"b":[[1]],"\u0000a":1}', 3],
    // sanitized key (invalid UTF-8 after the NUL)
    ["{\"\\u0000\xFF\":[[1]]}", 3],
    ["{\"\\u0000\xFF\":[[1]]}", 4],
    // keys that stdClass accepts
    ['{"":[[1]],"a\u0000":1}', 3],
    ['{"":[[1]],"a\u0000":1}', 4],
];
// more than 16 members, for merge_patch's indexed path
$wide = '{"k0":0';
for ($k = 1; $k <= 16; $k++) {
    $wide .= ',"k' . $k . '":0';
}
$rows[] = [$wide . ',"x":{"\u0000a":[[1]]}}', 4];
$rows[] = [$wide . ',"x":{"\u0000a":[[1]]}}', 5];
$flagsets = [0, JSON_INVALID_UTF8_IGNORE, JSON_INVALID_UTF8_SUBSTITUTE];
$file = __DIR__ . '/decode_depth_before_property_name.json';

foreach ($rows as $i => [$json, $depth]) {
    $codes = [];
    foreach ($flagsets as $flags) {
        json_decode($json, false, $depth, $flags);
        $native = json_last_error();
        $codes[] = $native;
        fastjson_decode($json, false, $depth, $flags);
        $got = ['decode' => fastjson_last_error()];
        file_put_contents($file, $json);
        fastjson_file_decode($file, false, $depth, $flags);
        $got['file'] = fastjson_last_error();
        fastjson_file_decode('data://text/plain;base64,' . base64_encode($json), false, $depth, $flags);
        $got['stream'] = fastjson_last_error();
        fastjson_pointer_get($json, '', false, $depth, $flags);
        $got['pointer'] = fastjson_last_error();
        fastjson_merge_patch('{}', $json, false, $depth, $flags);
        $got['merge'] = fastjson_last_error();
        fastjson_merge_patch($json, '{}', false, $depth, $flags);
        $got['merge target'] = fastjson_last_error();
        foreach ($got as $entry => $code) {
            if ($code !== $native) {
                echo "row $i flags $flags $entry: native $native, fastjson $code\n";
            }
        }
        // inside an array in a merge patch, two levels deeper
        $wrapped = '{"w":[' . $json . ']}';
        json_decode($wrapped, false, $depth + 2, $flags);
        $native = json_last_error();
        fastjson_merge_patch('{}', $wrapped, false, $depth + 2, $flags);
        $got = ['merge patch array' => fastjson_last_error()];
        // a patch that is not an object, one level deeper
        json_decode('[' . $json . ']', false, $depth + 1, $flags);
        if (json_last_error() !== $native) {
            echo "row $i flags $flags: wrapped natives differ\n";
        }
        fastjson_merge_patch('{}', '[' . $json . ']', false, $depth + 1, $flags);
        $got['merge list patch'] = fastjson_last_error();
        foreach ($got as $entry => $code) {
            if ($code !== $native) {
                echo "row $i flags $flags $entry: native $native, fastjson $code\n";
            }
        }
    }
    echo "$i d=$depth ", implode(',', $codes), "\n";
}
@unlink($file);
?>
--CLEAN--
<?php @unlink(__DIR__ . '/decode_depth_before_property_name.json'); ?>
--EXPECT--
0 d=3 1,1,1
1 d=4 9,9,9
2 d=5 9,9,9
3 d=3 1,1,1
4 d=4 9,9,9
5 d=5 1,1,1
6 d=6 9,9,9
7 d=3 1,1,1
8 d=4 9,9,9
9 d=2 1,1,1
10 d=3 9,9,9
11 d=1 1,1,1
12 d=2 9,9,9
13 d=3 9,9,9
14 d=3 1,1,1
15 d=3 5,1,1
16 d=4 5,9,9
17 d=3 1,1,1
18 d=4 0,0,0
19 d=4 1,1,1
20 d=5 9,9,9
