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

// Assert sharing directly, including under ASan with Zend allocation off.
$refcount = static function (string $value): int {
    ob_start();
    debug_zval_dump($value);
    $dump = ob_get_clean();
    if (!preg_match('/ refcount\((\d+)\)\s*$/D', $dump, $matches)) {
        throw new RuntimeException('Decoded string has no reference count');
    }
    return (int) $matches[1];
};
$short = array_slice($values, 0, 15);
$control = fastjson_decode(json_encode($short, JSON_THROW_ON_ERROR), true, 512, JSON_THROW_ON_ERROR);
$shared = fastjson_decode(json_encode($values, JSON_THROW_ON_ERROR), true, 512, JSON_THROW_ON_ERROR);
if ($control !== $short || $shared !== $values || count($control) !== 15 || count($shared) !== 16) {
    throw new RuntimeException('Unexpected grouped string fixture');
}
// Only the 16-element array can share. Check both groups rather than
// depending on the temporary references added by debug_zval_dump itself.
foreach ([0, 4] as $i) {
    if ($refcount($shared[$i]) <= $refcount($control[$i])) {
        throw new RuntimeException('Equal decoded strings were not shared');
    }
}
echo "OK\n";
?>
--EXPECT--
OK
