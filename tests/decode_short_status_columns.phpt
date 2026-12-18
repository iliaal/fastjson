--TEST--
Four-byte repeated strings share in eligible flat arrays without changing neighboring values
--EXTENSIONS--
fastjson
--FILE--
<?php
$refcount = static function (string $value): int {
    ob_start();
    debug_zval_dump($value);
    $dump = ob_get_clean();
    if (!preg_match('/ refcount\((\d+)\)\s*$/D', $dump, $matches)) {
        throw new RuntimeException('Missing string reference count');
    }
    return (int) $matches[1];
};
$file = tempnam(sys_get_temp_dir(), 'fastjson-status-');
try {
    foreach ([
        ['OPEN', 'OPEN', 'HELD', 'HELD'],
        ['OPEN', 'HELD', 'OPEN', 'HELD'],
    ] as $start) {
        $row = [...$start, null, 'OPEN', 'HELD', 'OPEn', "OP\0N", [], 'OPEN',
            'HELD', 'OPEN', 'ON', 'HELD', 'OPEN'];
        $json = json_encode($row, JSON_THROW_ON_ERROR);
        $wrapped = '{"column":' . $json . '}';
        file_put_contents($file, $json);
        $short = fastjson_decode(json_encode(array_slice($row, 0, 15)), true);
        foreach ([
            fastjson_decode($json, true),
            fastjson_file_decode($file, true),
            fastjson_pointer_get($wrapped, '/column', true),
            fastjson_merge_patch('{"column":[]}', $wrapped, true)['column'],
        ] as $decoded) {
            if ($decoded !== $row || $refcount($decoded[0]) <= $refcount($short[0])) {
                throw new RuntimeException('Four-byte status array did not share without changing values');
            }
            $decoded[0][0] = 'o';
            if ($decoded[0] !== 'oPEN' || $decoded[5] !== 'OPEN') {
                throw new RuntimeException('Writing one status changed another');
            }
        }
        foreach ([
            [$row, JSON_INVALID_UTF8_SUBSTITUTE],
            [[...$row, ['OPEN']], 0],
            [array_fill(0, 16, 'NEW'), 0],
        ] as [$fallback, $flag]) {
            $decoded = fastjson_decode(json_encode($fallback), true, 512, $flag);
            if ($decoded !== $fallback || $refcount($decoded[0]) !== $refcount($short[0])) {
                throw new RuntimeException('Unexpected fallback sharing or output');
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
