--TEST--
Nullable repeated strings in flat JSON columns share storage without changing values
--EXTENSIONS--
fastjson
--FILE--
<?php
$refs = static function (string $value): int {
    ob_start();
    debug_zval_dump($value);
    preg_match('/ refcount\((\d+)\)\s*$/D', ob_get_clean(), $m);
    return (int) ($m[1] ?? 0);
};
$file = tempnam(sys_get_temp_dir(), 'fastjson-nullable-');
try {
    foreach ([4, 32, 128] as $width) {
        $a = str_repeat('A', $width);
        $b = str_repeat('B', $width);
        $c = substr_replace($a, 'X', $width - 1);
        $nul = substr_replace($a, "\0", 1, 1);
        $control = fastjson_decode(json_encode([$a]), true);
        foreach ([
            [null, $a, null, $a, null, $a, null, $a],
            [$a, null, $a, null, $a, null, $a, null],
            [null, $a, null, $a, false, null, null, null],
            [null, $a, null, $b, null, $a, null, $b],
            [$a, null, $b, null, $a, null, $b, null],
        ] as $prefix) {
            $row = [...$prefix, $a, $b, $c, $nul, true, [], $a, $b, $a, $b, $a];
            $json = json_encode($row, JSON_THROW_ON_ERROR);
            $wrapped = '{"column":' . $json . '}';
            file_put_contents($file, $json);
            foreach ([
                fastjson_decode($json, true, 512, JSON_THROW_ON_ERROR),
                fastjson_file_decode($file, true, 512, JSON_THROW_ON_ERROR),
                fastjson_pointer_get($wrapped, '/column', true, 512, JSON_THROW_ON_ERROR),
                fastjson_merge_patch('{"column":[]}', $wrapped, true, 512, JSON_THROW_ON_ERROR)['column'],
            ] as $decoded) {
                if ($decoded !== $row || $refs($decoded[array_search($a, $row, true)]) <= $refs($control[0])) {
                    throw new RuntimeException('Nullable repeated values were not shared correctly');
                }
                $i = array_search($a, $row, true);
                $decoded[$i][0] = 'Z';
                $rowCopy = $row;
                $rowCopy[$i][0] = 'Z';
                if ($decoded !== $rowCopy) {
                    throw new RuntimeException('Writing one value changed another');
                }
            }
            foreach ([JSON_INVALID_UTF8_IGNORE, JSON_INVALID_UTF8_SUBSTITUTE] as $flags) {
                $decoded = fastjson_decode($json, true, 512, $flags);
                if ($decoded !== $row || $refs($decoded[array_search($a, $row, true)]) !== $refs($control[0])) {
                    throw new RuntimeException('UTF-8 handling path unexpectedly shared values');
                }
            }
        }
    }

    $a = str_repeat('A', 32);
    $b = str_repeat('B', 32);
    $c = str_repeat('C', 32);
    foreach ([
        [null, $a, null, $a, null, $a, null, $a, null, $a, null, $a, null, $a, null],
        [null, $a, null, $a, null, $a, null, $a, null, $a, null, $a, null, $a, null, [$a]],
        [null, $a, null, null, null, null, null, null, $a, null, $a, null, $a, null, $a, null],
        [$a, null, false, null, $a, null, $a, null, $a, null, $a, null, $a, null, $a, null],
        [true, $a, null, $a, null, $a, null, $a, null, $a, null, $a, null, $a, null, $a],
        [null, $a, null, $b, null, $a, null, $c, null, $a, null, $b, null, $a, null, $b],
        [null, $a, null, $b, null, $c, null, $b, null, $a, null, $b, null, $a, null, $b],
        [null, $a, null, $b, null, $a . '!', null, $b, null, $a, null, $b, null, $a, null, $b],
        [null, $a, null, $b, null, $a, null, $b . '!', null, $a, null, $b, null, $a, null, $b],
        [null, $a, null, $b, null, $a, null, null, $b, null, $a, null, $b, null, $a, null],
        [null, $a, null, $a . '!', null, $a, null, $a, null, $a, null, $a, null, $a, null, $a],
        [null, null, $a, null, $a, null, $a, null, $a, null, $a, null, $a, null, $a, null],
        ...array_map(static fn($width) => array_merge(...array_fill(0, 8, [null, str_repeat('Q', $width)])), [3, 129]),
    ] as $row) {
        $decoded = fastjson_decode(json_encode($row, JSON_THROW_ON_ERROR), true);
        if ($decoded !== $row) {
            throw new RuntimeException('A nonqualifying sample changed values');
        }
        foreach (array_unique(array_filter($row, 'is_string')) as $i => $value) {
            $single = fastjson_decode(json_encode([$value]), true);
            if ($refs($decoded[$i]) !== $refs($single[0])) {
                throw new RuntimeException('A nonqualifying sample unexpectedly shared a value');
            }
        }
    }
} finally {
    unlink($file);
}
echo "OK\n";
?>
--EXPECT--
OK
