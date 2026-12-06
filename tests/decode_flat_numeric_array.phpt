--TEST--
fastjson preserves value types and depth in long flat arrays that start with a number
--EXTENSIONS--
fastjson
--FILE--
<?php
$members = [
    '0', '-1', '1.0', '-0.0', '2147483647', '2147483648', '-2147483649',
    '9223372036854775807', '9223372036854775808', '18446744073709551616',
    '"\u0022"', 'true', 'false', 'null', '[]', '{}', '"a"', '"\u0000"', '"é"',
];
foreach ([15, 16, count($members)] as $length) {
    $flat = '[' . implode(',', array_slice($members, 0, $length)) . ']';
    $nested = substr($flat, 0, -1) . ',[42]]';
    foreach ([$flat, $nested] as $json) {
        foreach ([0, JSON_BIGINT_AS_STRING, JSON_INVALID_UTF8_SUBSTITUTE] as $flags) {
            $native = json_decode($json, true, 512, $flags | JSON_THROW_ON_ERROR);
            $decoded = fastjson_decode($json, true, 512, $flags | JSON_THROW_ON_ERROR);
            $pointed = fastjson_pointer_get('{"v":' . $json . '}', '/v', true, 512, $flags | JSON_THROW_ON_ERROR);
            if (serialize($native) !== serialize($decoded) || serialize($decoded) !== serialize($pointed)) {
                throw new RuntimeException("Mismatched scalar or container in $json, flags $flags");
            }
        }
    }
}
$utf8 = '[' . str_repeat('0,', 16) . '"bad' . chr(255) . 'label"]';
foreach ([JSON_INVALID_UTF8_IGNORE, JSON_INVALID_UTF8_SUBSTITUTE] as $flags) {
    $want = json_decode($utf8, true, 512, $flags | JSON_THROW_ON_ERROR);
    if (fastjson_decode($utf8, true, 512, $flags | JSON_THROW_ON_ERROR) !== $want) {
        throw new RuntimeException('Mismatched invalid UTF-8 handling');
    }
}
// Native PHP can append a source location; only fastjson's message is fixed.
$flat = '[' . str_repeat('0,', 16) . '[]]';
foreach ([0, JSON_INVALID_UTF8_IGNORE] as $flags) {
    foreach (['json_decode', 'fastjson_decode'] as $decode) {
        try {
            $decode($flat, true, 2, $flags | JSON_THROW_ON_ERROR);
            throw new RuntimeException('Accepted an empty container past the depth limit');
        } catch (JsonException $e) {
            if ($e->getCode() !== JSON_ERROR_DEPTH
                || ($decode === 'fastjson_decode' && $e->getMessage() !== 'Maximum stack depth exceeded')) {
                throw $e;
            }
        }
    }
}
echo "OK\n";
?>
--EXPECT--
OK
