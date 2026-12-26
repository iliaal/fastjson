--TEST--
fastjson decode reuses equal strings from previous sibling records without changing values
--EXTENSIONS--
fastjson
json
--FILE--
<?php
function refs(string $value): int {
    ob_start();
    debug_zval_dump($value);
    preg_match('/refcount\((\d+)\)/', ob_get_clean(), $matches);
    return (int)($matches[1] ?? 0);
}
function check(bool $ok, string $message): void {
    if (!$ok) throw new RuntimeException($message);
}
$records = array_fill(0, 80, [
    'status'=>'Awaiting carrier collection',
    'detail'=>['warehouse'=>'Montréal distribution centre'],
    'list'=>['Same text','Same text'],
    'binary'=>"alpha\0beta",
]);
$input = json_encode(['rows'=>$records], JSON_UNESCAPED_UNICODE);
$file = tempnam(sys_get_temp_dir(), 'fastjson-repeat-');
file_put_contents($file, $input);
try {
    foreach ([true,false] as $assoc) {
        $want = json_decode($input, $assoc);
        $rows = is_array($want) ? $want['rows'] : $want->rows;
        $variants = [
            fastjson_decode($input, $assoc),
            fastjson_file_decode($file, $assoc),
            fastjson_merge_patch('{}', $input, $assoc),
            fastjson_pointer_get($input, '/rows', $assoc),
        ];
        foreach ($variants as $i=>$decoded) {
            $list = $i === 3 ? $decoded : ($assoc ? $decoded['rows'] : $decoded->rows);
            check(serialize($list) === serialize($rows), "different values $i");
            $first = (array)$list[0];
            check(refs($first['status']) > 70, "status not shared $i");
            check(refs(((array)$first['detail'])['warehouse']) > 70, "nested field not shared $i");
            check(refs($first['list'][0]) > 140, "nested list not shared $i");
            check(refs($first['binary']) > 70, "NUL-containing value not shared $i");
            if ($assoc) $list[0]['status'][0] = 'x';
            else $list[0]->status[0] = 'x';
            check(((array)$list[1])['status'] === $records[1]['status'], "write leaked $i");
        }
    }
} finally {
    unlink($file);
}
echo "entry points, nested values, independent writes\n";

foreach ([3,4,128,129] as $len) {
    $j=json_encode(array_fill(0, 40, ['field'=>str_repeat('x',$len)]));
    $r=fastjson_decode(str_pad($j, max(4096, strlen($j))), true);
    check((refs($r[0]['field']) > 30) === ($len>=4 && $len<=128), "length $len");
}
$j=json_encode(array_fill(0,20,['field'=>'abcd']));
foreach ([4095,4096,4097] as $len) {
    $r=fastjson_decode(str_pad($j,$len), true);
    check((refs($r[0]['field']) > 15) === ($len>=4096), "input length $len");
}
foreach ([JSON_INVALID_UTF8_IGNORE, JSON_INVALID_UTF8_SUBSTITUTE] as $flag) {
    $r=fastjson_decode(str_pad($j,4096),true,512,$flag);
    check(refs($r[0]['field']) < 10, 'UTF-8 handling path');
}
echo "sharing boundaries\n";

$cases = [
    '[{"x":"abcdX"},{"x":"abcd"},{"x":"abce"}]',
    '[{"x":42},{"x":"abcd"},{"x":null},{"x":"abcd"},{"x":{}},{"x":"abcd"}]',
    '[1,2,3,4,"abcd","abce",null,"abcd"]',
    '[{"a":"same","b":"same"},{"a":"same","a":"diff","b":"same"},{"b":"same","a":"diff"}]',
    '[{"a":{"x":"same"}},{"a":{"x":"same","x":"diff"}},{"a":{"x":"same"}}]',
    '[{"a":["same","same"]},{"a":["same","sAme","same"]},{"a":["same\u0000Q","same\u0000R"]}]',
    '[{"0":"same","a":"same"},{"0":"diff","a":"same"},{"a":"same","0":"same"}]',
    '[{"x":"same"},{"x":"s\u0061me"},{"x":"same"}]',
    '[{"x":"same"},{"x":"same","\u0000bad":{"a":{}}}]',
    "[{\"x\":\"same\"},{\"x\":\"sa\xffme\"},{\"x\":\"same\"}]",
    "[{\"x\":{\"y\":\"same\"}},{\"x\":{\"y\":\"sa\xffme\"}},{\"x\":{\"y\":\"same\"}}]",
];
$n=0;
foreach ($cases as $i => $j) {
    $j=str_pad($j,4096);
    foreach ([true,false] as $assoc) {
        foreach ([0, JSON_INVALID_UTF8_IGNORE, JSON_INVALID_UTF8_SUBSTITUTE] as $flags) {
            /* With malformed UTF-8 deeper than the depth limit, fastjson
             * reports the parse error before walking the result. */
            foreach ([512, $i === count($cases) - 1 ? 4 : 3] as $depth) {
                $want=json_decode($j,$assoc,$depth,$flags);$error=json_last_error();
                $got=fastjson_decode($j,$assoc,$depth,$flags);
                check(serialize($want)===serialize($got) && $error===fastjson_last_error(), "parity $n");
                $n++;
            }
        }
    }
}
echo "$n comparison cases\n";
?>
--EXPECT--
entry points, nested values, independent writes
sharing boundaries
132 comparison cases
