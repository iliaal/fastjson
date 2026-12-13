--TEST--
Fastjson preserves compact associative scalar prefixes and the first fallback value
--EXTENSIONS--
fastjson
--FILE--
<?php
function inventory(int $count): array {
    $stock = true;
    $map = ['sku/first' => &$stock, -2 => PHP_INT_MIN, 'empty' => null, 'off' => false];
    for ($i = 4; $i < $count; $i++) {
        $map["sku-$i"] = $i * 5;
    }
    return $map;
}

$cases = [inventory(15), inventory(16), inventory(64)];
$withHole = inventory(32);
unset($withHole['sku-7']);
$cases[] = $withHole;
$late = inventory(42);
$late['sku-37'] = ['warehouse' => 7, 'open' => false];
$late['sku-38'] = 2.5;
$late['sku-39'] = '0007';
$cases[] = $late;
$cases[] = ['sku-early' => 'in stock'] + inventory(26);

$path = tempnam(sys_get_temp_dir(), 'fastjson-');
try {
    foreach ($cases as $data) {
        foreach ([0, JSON_PRETTY_PRINT, JSON_NUMERIC_CHECK, JSON_UNESCAPED_SLASHES] as $flags) {
            $want = json_encode($data, $flags);
            if (fastjson_encode($data, $flags) !== $want
                || !fastjson_file_encode($path, $data, $flags)
                || file_get_contents($path) !== $want) {
                throw new RuntimeException('Associative encoding changed');
            }
        }
    }
    echo "all associative encodes match\n";
} finally {
    unlink($path);
}
?>
--EXPECT--
all associative encodes match
