--TEST--
fastjson_encode: JSON_HEX_* on large strings (>= 256 KiB) and \uXXXX-adjacent escapes match ext/json
--EXTENSIONS--
fastjson
--FILE--
<?php

// fastjson_write_hex_json_string() writes strings longer than 2 KiB in
// pieces. The small-string path is covered by encode_hex_flags.phpt; this
// test covers strings of 120,000 to 262,345 bytes.

$prefix = str_repeat('a', 256 * 1024);

// Mostly-clean ASCII with an escape-heavy tail.
$fused = $prefix . str_repeat('<>&\'\\', 40) . '"';

// Escape-dense from the first byte outgrows the first reserve.
$dense = str_repeat('<>&\'"\\', 40000);

// Non-ASCII adjacent to quote/backslash, with and without \uXXXX output.
$uni = str_repeat("é\\\"", 30000);

$cases = [
    [$prefix . '"', 0],
    [$prefix . '\\', 0],
    [$prefix . '<>&\'', 0],
    [$fused, 0],
    [$dense, 0],
    [$uni, 0],
    [$uni, JSON_UNESCAPED_UNICODE],
    [$prefix . "é\"\\", JSON_HEX_QUOT | JSON_HEX_AMP],
];

$flags = [
    "TAG"  => JSON_HEX_TAG,
    "APOS" => JSON_HEX_APOS,
    "QUOT" => JSON_HEX_QUOT,
    "AMP"  => JSON_HEX_AMP,
    "ALL"  => JSON_HEX_TAG | JSON_HEX_APOS | JSON_HEX_QUOT | JSON_HEX_AMP,
    "ALL+UNESC_SLASH" => JSON_HEX_TAG | JSON_HEX_APOS | JSON_HEX_QUOT | JSON_HEX_AMP | JSON_UNESCAPED_SLASHES,
];

$diverge = 0;
$broken = 0;
foreach ($cases as [$in, $extra]) {
    foreach ($flags as $name => $f) {
        $fl = $f | $extra;
        $fj = fastjson_encode($in, $fl);
        $rj = json_encode($in, $fl);
        if ($fj !== $rj) {
            $diverge++;
            printf("DIVERGE len=%d extra=%d flag=%s fj=%s rj=%s\n",
                strlen($in), $extra, $name,
                substr($fj, 0, 40), substr($rj, 0, 40));
        }
        if ($fj !== false && json_decode($fj) !== $in) {
            $broken++;
            printf("BROKEN  len=%d extra=%d flag=%s\n", strlen($in), $extra, $name);
        }
    }
}
echo "diverge=$diverge broken=$broken\n";
?>
--EXPECT--
diverge=0 broken=0
