--TEST--
Nullable string samples preserve adjacent sharing after mixed-width outliers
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
$a = 'OPEN';
$b = 'HELD';
$wide = 'READY-FOR-DISPATCH';
$file = tempnam(sys_get_temp_dir(), 'fastjson-widths-');
try {
    foreach ([
        [null, $a, null, $a],
        array_merge(...array_fill(0, 64, [null, $a])),
        [null, $a, null, $b, null, $a, null, $b],
        [$a, null, $a, null],
        [$a, null, $b, null, $a, null, $b, null],
    ] as $prefix) {
        $firstWide = count($prefix);
        $row = [...$prefix, ...array_fill(0, 1024, $wide), true, [], $a, null, $a];
        $json = json_encode($row, JSON_THROW_ON_ERROR);
        $wrapped = '{"column":' . $json . '}';
        file_put_contents($file, $json);
        foreach ([
            fastjson_decode($json, true, 512, JSON_THROW_ON_ERROR),
            fastjson_file_decode($file, true, 512, JSON_THROW_ON_ERROR),
            fastjson_pointer_get($wrapped, '/column', true, 512, JSON_THROW_ON_ERROR),
            fastjson_merge_patch('{"column":[]}', $wrapped, true, 512, JSON_THROW_ON_ERROR)['column'],
        ] as $decoded) {
            $single = fastjson_decode(json_encode([$wide]), true);
            if ($decoded !== $row || $refs($decoded[$firstWide]) <= $refs($single[0])) {
                throw new RuntimeException('Mixed-width adjacent sharing lost');
            }
            $firstShort = array_search($a, $row, true);
            $singleShort = fastjson_decode(json_encode([$a]), true);
            if ($refs($decoded[$firstShort]) <= $refs($singleShort[0])) {
                throw new RuntimeException('Nullable sample sharing lost');
            }
            $decoded[$firstWide][0] = 'X';
            $rowCopy = $row;
            $rowCopy[$firstWide][0] = 'X';
            if ($decoded !== $rowCopy) {
                throw new RuntimeException('Shared outlier change escaped its cell');
            }
        }
        foreach ([JSON_INVALID_UTF8_IGNORE, JSON_INVALID_UTF8_SUBSTITUTE] as $flags) {
            if (fastjson_decode($json, true, 512, $flags) !== $row) {
                throw new RuntimeException('UTF-8 repair changed a valid row');
            }
        }
    }

    // The generic walk also predicts the first value from a previous sibling.
    $row = [[$a], [$a, null, $a, null, ...array_fill(0, 1024, $wide)]];
    $decoded = fastjson_decode(json_encode($row, JSON_THROW_ON_ERROR), true);
    $single = fastjson_decode(json_encode([$a]), true);
    if ($decoded !== $row || $refs($decoded[0][0]) <= $refs($single[0])) {
        throw new RuntimeException('First-value sibling sharing lost');
    }
} finally {
    unlink($file);
}
echo "OK\n";
?>
--EXPECT--
OK
