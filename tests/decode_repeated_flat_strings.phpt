--TEST--
Long grouped strings in flat decoded arrays share storage without changing values
--EXTENSIONS--
fastjson
--FILE--
<?php
$a = 'warehouse north / stock available';
$b = 'warehouse south / stock available';
$values = [$a, $a, null, $a, $b, $b, $a, '', 'short', $a, true, [], $b, $a, $a . '!', $a];
$file = tempnam(sys_get_temp_dir(), 'fastjson-strings-');
try {
    foreach ([
        array_slice($values, 0, 15),
        $values,
        [...$values, [$a, $a]],
        [...$values, substr_replace($a, "\0", 15, 1)],
        [...$values, str_repeat('é', 64), str_repeat('é', 64)],
    ] as $row) {
        $json = json_encode($row, JSON_THROW_ON_ERROR);
        $wrapped = '{"column":' . $json . '}';
        file_put_contents($file, $json);
        foreach ([JSON_THROW_ON_ERROR, JSON_THROW_ON_ERROR | JSON_INVALID_UTF8_SUBSTITUTE] as $flags) {
            foreach ([
                fastjson_decode($json, true, 512, $flags),
                fastjson_file_decode($file, true, 512, $flags),
                fastjson_pointer_get($wrapped, '/column', true, 512, $flags),
                fastjson_merge_patch('{"column":[]}', $wrapped, true, 512, $flags)['column'],
            ] as $decoded) {
                if ($decoded !== $row || count($decoded) !== count($row)) {
                    throw new RuntimeException('Changed a column value');
                }
                $decoded[0][0] = 'W';
                if ($decoded[1] !== $a || $decoded[0] !== ucfirst($a)) {
                    throw new RuntimeException('A write changed a sibling string');
                }
            }
        }
    }
} finally {
    unlink($file);
}

// PHP 8.1 has no peak reset. Also leave the functional checks enabled for
// allocators that do not report Zend heap usage.
if (function_exists('memory_reset_peak_usage') && memory_get_usage() > 0) {
    // Two documents of equal byte size with the same array shape isolate the
    // cost of allocating each string versus sharing each group.
    $grouped = [];
    $unique = [];
    for ($i = 0; $i < 4096; $i++) {
        $grouped[] = sprintf('warehouse-%04d / stock available', intdiv($i, 16));
        $unique[] = sprintf('warehouse-%04d / stock available', $i);
    }
    $repeated = json_encode($grouped, JSON_THROW_ON_ERROR);
    $control = json_encode($unique, JSON_THROW_ON_ERROR);
    if (strlen($repeated) !== strlen($control)) {
        throw new RuntimeException('Mismatched control size');
    }
    $peak = static function (string $json, array $expected): int {
        $start = memory_get_usage();
        memory_reset_peak_usage();
        $result = fastjson_decode($json, true, 512, JSON_THROW_ON_ERROR);
        $bytes = memory_get_peak_usage() - $start;
        if ($result !== $expected || count($result) !== 4096) {
            throw new RuntimeException('Changed a measured column value');
        }
        return $bytes;
    };
    if ($peak($repeated, $grouped) * 100 >= $peak($control, $unique) * 85) {
        throw new RuntimeException('Grouped strings did not reduce peak memory');
    }
}
echo "OK\n";
?>
--EXPECT--
OK
