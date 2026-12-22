--TEST--
fastjson retains exact decimal strings for integers outside the PHP int range
--EXTENSIONS--
fastjson
--FILE--
<?php
$values = [
    '0', '1', '-1', '2147483647', '2147483648', '-2147483648', '-2147483649',
    '4294967295', '4294967296', '9999999999999999', '10000000000000000',
    '9223372036854775807', '9223372036854775808', '9223372036854775809',
    '-9223372036854775808', '-9223372036854775809',
    '9999999999999999999', '10000000000000000000',
    '18446744073709551614', '18446744073709551615', '18446744073709551616',
    '1e20', '-12.25',
];
for ($i = 0; $i < 240; $i++) {
    $values[] = '18446744073709' . sprintf('%06d', 500000 + $i);
}
$file = tempnam(sys_get_temp_dir(), 'fastjson-bigint-');
try {
    foreach ([$values, array_slice($values, 0, 15)] as $items) {
        $list = '[' . implode(',', $items) . ']';
        $obj = '{"ids":' . $list . '}';
        file_put_contents($file, $obj);
        foreach ([0, JSON_BIGINT_AS_STRING,
                  JSON_BIGINT_AS_STRING | JSON_INVALID_UTF8_IGNORE,
                  JSON_BIGINT_AS_STRING | JSON_INVALID_UTF8_SUBSTITUTE] as $flags) {
            foreach ([true, false] as $assoc) {
                $want = json_decode($list, $assoc, 512, $flags);
                $decoded = fastjson_decode($obj, $assoc, 512, $flags);
                $fromFile = fastjson_file_decode($file, $assoc, 512, $flags);
                $merged = fastjson_merge_patch('{}', $obj, $assoc, 512, $flags);
                foreach ([
                    fastjson_decode($list, $assoc, 512, $flags),
                    fastjson_decode($items[12], $assoc, 512, $flags),
                    $assoc ? $decoded['ids'] : $decoded->ids,
                    $assoc ? $fromFile['ids'] : $fromFile->ids,
                    fastjson_pointer_get($obj, '/ids', $assoc, 512, $flags),
                    $assoc ? $merged['ids'] : $merged->ids,
                ] as $index => $got) {
                    $expected = $index === 1 ? $want[12] : $want;
                    if ($got !== $expected) {
                        throw new RuntimeException("Numeric conversion differs: path $index, flags $flags");
                    }
                }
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
