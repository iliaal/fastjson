--TEST--
Fastjson direct-write string and key fast paths match json_encode() across flags and errors
--EXTENSIONS--
fastjson
json
--FILE--
<?php
declare(strict_types=1);

function assertSameEncode(mixed $value, int $flags = 0, string $label = ''): void {
    $got = fastjson_encode($value, $flags);
    $gotErr = fastjson_last_error();
    $exp = json_encode($value, $flags);
    $expErr = json_last_error();
    if ($got !== $exp || $gotErr !== $expErr) {
        echo "MISMATCH ($label, flags=$flags):\n";
        echo "  gotErr=$gotErr expErr=$expErr\n";
        echo "  got=" . var_export(is_string($got) ? substr($got, 0, 120) : $got, true) . "\n";
        echo "  exp=" . var_export(is_string($exp) ? substr($exp, 0, 120) : $exp, true) . "\n";
        exit(1);
    }
}

$ref = 'referenced';
$packedStrings = [
    '',
    'a',
    '1234567',
    '12345678',
    '123456789012345',
    '1234567890123456',
    'clean/slash\\back"quote' . "\n\r\t\x00\x1f",
    "caf\xc3\xa9 \xe2\x82\xac \xf0\x9f\x98\x80",
    '<tag>&\'quote"',
    '<tag>',
    'x>y',
    'a&b',
    "it's",
    '42',
    '-3.5',
    ' 1e2',
    '1e500',
    &$ref,
    str_repeat('x', 8191),
    str_repeat('y', 8192),
    str_repeat('z', 8193),
];

$flagSets = [
    0,
    JSON_PRETTY_PRINT,
    JSON_UNESCAPED_SLASHES,
    JSON_UNESCAPED_UNICODE,
    JSON_UNESCAPED_SLASHES | JSON_UNESCAPED_UNICODE,
    JSON_NUMERIC_CHECK,
    JSON_NUMERIC_CHECK | JSON_PRETTY_PRINT,
    JSON_HEX_TAG,
    JSON_HEX_AMP,
    JSON_HEX_APOS,
    JSON_HEX_QUOT,
    JSON_HEX_TAG | JSON_HEX_AMP | JSON_HEX_APOS | JSON_HEX_QUOT,
    JSON_HEX_TAG | JSON_HEX_AMP | JSON_HEX_APOS | JSON_HEX_QUOT | JSON_PRETTY_PRINT,
    JSON_FORCE_OBJECT,
    JSON_FORCE_OBJECT | JSON_PRETTY_PRINT,
];

foreach ($flagSets as $flags) {
    assertSameEncode($packedStrings, $flags, 'packedStrings');
}

/* Packed list with invalid UTF-8 at index 0 and index 1+ (exercises leading_comma=false and true). */
$badList0 = ["bad\xFFtail", 'ok'];
$badList1 = ['first', "prefix\xFFtail", 'after'];
foreach ([0, JSON_PRETTY_PRINT, JSON_PARTIAL_OUTPUT_ON_ERROR, JSON_PARTIAL_OUTPUT_ON_ERROR | JSON_PRETTY_PRINT, JSON_INVALID_UTF8_IGNORE, JSON_INVALID_UTF8_SUBSTITUTE] as $flags) {
    assertSameEncode($badList0, $flags, 'badList0');
    assertSameEncode($badList1, $flags, 'badList1');
}

/* Associative arrays: small (<16) and large (>=16), string & integer keys, mixed scalar & container values. */
$smallAssoc = [
    'id' => 101,
    'sku' => 'SKU-0001',
    'flag' => true,
    'off' => false,
    'empty' => null,
    'num_str' => '99',
    'slash/key' => 'a/b',
    '<hex>&\'"' => '<val>&\'"',
    '<k>' => '<tag>',
    'a&b' => 'x&y',
    "k'1" => "it's",
    "utf8_\xc3\xa9" => "val_\xe2\x82\xac",
    0 => 'zero_int_key',
    -7 => 'neg_int_key',
    str_repeat('k', 8192) => str_repeat('v', 8192),
];
$largeAssoc = [];
for ($i = 0; $i < 24; $i++) {
    $largeAssoc["k_$i"] = match ($i % 5) {
        0 => "val_$i",
        1 => $i,
        2 => ($i & 1) === 0,
        3 => null,
        4 => $i + 0.5,
    };
}
foreach ($flagSets as $flags) {
    assertSameEncode($smallAssoc, $flags, 'smallAssoc');
    assertSameEncode($largeAssoc, $flags, 'largeAssoc');
}

/* Invalid UTF-8 keys and values in associative arrays (first and subsequent entries). */
$badKey0 = ["k\xFF0" => 'v0', 'k1' => 'v1'];
$badKey1 = ['k0' => 'v0', "k\xFF1" => 'v1', 'k2' => 'v2'];
$badVal0 = ['k0' => "v\xFF0", 'k1' => 'v1'];
$badVal1 = ['k0' => 'v0', 'k1' => "v\xFF1", 'k2' => 'v2'];
foreach ([0, JSON_PRETTY_PRINT, JSON_PARTIAL_OUTPUT_ON_ERROR, JSON_PARTIAL_OUTPUT_ON_ERROR | JSON_PRETTY_PRINT, JSON_INVALID_UTF8_IGNORE, JSON_INVALID_UTF8_SUBSTITUTE] as $flags) {
    assertSameEncode($badKey0, $flags, 'badKey0');
    assertSameEncode($badKey1, $flags, 'badKey1');
    assertSameEncode($badVal0, $flags, 'badVal0');
    assertSameEncode($badVal1, $flags, 'badVal1');
}

/* Declared-property DTO object (compact & pretty, clean, escaped, hex, numeric, large, invalid UTF-8). */
class FastStringDto {
    public function __construct(
        public int $id,
        public string $name,
        public bool $active,
        public ?string $note,
        public string $numStr,
        public string $hexStr,
        public string $escStr,
        public string $bigStr,
    ) {}
}
$dto = new FastStringDto(
    7,
    'widget',
    true,
    null,
    '123',
    '<a>&\'b"',
    "line1\n/path\\end",
    str_repeat('d', 8192),
);
/* Sole guard for slow/pretty list and declared-property DTO JSON_NUMERIC_CHECK paths; keep intact. */
$dtoCleanHex = new FastStringDto(
    8,
    '<tag>',
    false,
    'a&b',
    '456',
    "it's",
    'x>y',
    'plain',
);
foreach ($flagSets as $flags) {
    assertSameEncode($dto, $flags, 'dto');
    assertSameEncode($dtoCleanHex, $flags, 'dtoCleanHex');
}

$badDto = new FastStringDto(1, "ok", true, "bad\xFFutf8", '1', 'a', 'b', 'c');
foreach ([0, JSON_PRETTY_PRINT, JSON_PARTIAL_OUTPUT_ON_ERROR, JSON_PARTIAL_OUTPUT_ON_ERROR | JSON_PRETTY_PRINT, JSON_INVALID_UTF8_IGNORE, JSON_INVALID_UTF8_SUBSTITUTE] as $flags) {
    assertSameEncode($badDto, $flags, 'badDto');
}

/* fastjson_file_encode() and fastjson_pointer_set() replacement value parity. */
$tmp = tempnam(sys_get_temp_dir(), 'fastjson-str-');
try {
    $ok = fastjson_file_encode($tmp, $smallAssoc);
    if (!$ok || file_get_contents($tmp) !== json_encode($smallAssoc)) {
        echo "MISMATCH file_encode\n";
        exit(1);
    }
} finally {
    unlink($tmp);
}

$patched = fastjson_pointer_set('{"a":null}', '/a', $packedStrings);
if ($patched !== '{"a":' . json_encode($packedStrings) . '}') {
    echo "MISMATCH pointer_set\n";
    exit(1);
}

echo "OK\n";
?>
--EXPECT--
OK
