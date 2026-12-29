--TEST--
Nullable flat scalar columns preserve decoded types, depth and repeated trailing strings
--EXTENSIONS--
fastjson
--FILE--
<?php
$file = tempnam(sys_get_temp_dir(), 'fastjson-mixed-scalars-');
function paths(string $json, string $file, bool $assoc, int $depth, int $flags): array {
    file_put_contents($file, $json);
    $wrapped = '{"column":' . $json . '}';
    $merged = fastjson_merge_patch('{"column":[]}', $wrapped, $assoc, $depth + 1, $flags);
    $original = fastjson_merge_patch($wrapped, '{}', $assoc, $depth + 1, $flags);
    return [
        fastjson_decode($json, $assoc, $depth, $flags),
        fastjson_file_decode($file, $assoc, $depth, $flags),
        fastjson_pointer_get($wrapped, '/column', $assoc, $depth + 1, $flags),
        $assoc ? $merged['column'] : $merged->column,
        $assoc ? $original['column'] : $original->column,
    ];
}
function refcount(string $value): int {
    ob_start();
    debug_zval_dump($value);
    $dump = ob_get_clean();
    if (!preg_match('/ refcount\((\d+)\)\s*$/D', $dump, $matches)) {
        throw new RuntimeException('Decoded string has no reference count');
    }
    return (int) $matches[1];
}
try {
    $prefix = ['null', 'true', '-42'];
    $tail = ['false', '0', '-0.0', '1.5', '2147483648', '-2147483649', '9223372036854775808',
        '18446744073709551616', '"a"', '"\u0000"', '"é"', 'null', '[]', '{}'];
    $cases = 0;
    // Exhaust all four-item mixes, including the previously optimized
    // homogeneous cases. Add short, flat and nonflat arrays.
    foreach ($prefix as $a) foreach ($prefix as $b) foreach ($prefix as $c) foreach ($prefix as $d) {
        $row = [$a, $b, $c, $d, ...$tail];
        foreach ([array_slice($row, 0, 15), array_slice($row, 0, 16), $row, [...$row, '[42]']] as $items) {
            $json = '[' . implode(',', $items) . ']';
            foreach ([false, true] as $assoc) {
                foreach ([0, JSON_BIGINT_AS_STRING, JSON_INVALID_UTF8_IGNORE,
                    JSON_BIGINT_AS_STRING | JSON_INVALID_UTF8_SUBSTITUTE] as $flags) {
                    $flags |= JSON_THROW_ON_ERROR;
                    $want = json_decode($json, $assoc, 512, $flags);
                    foreach (paths($json, $file, $assoc, 511, $flags) as $got) {
                        if (serialize($got) !== serialize($want)) {
                            throw new RuntimeException("Changed a mixed column: $json, $flags");
                        }
                        $cases++;
                    }
                }
            }
        }
    }

    $a = str_repeat('arrival delayed ', 4);
    $b = substr_replace($a, "X", 5, 1);
    $nul = substr_replace($a, "\0", 10, 1);
    // Large input activates the generic walk's sibling string predictor.
    // A mixed scalar prefix must not lose it; different same-length bytes,
    // embedded NULs, and scalar interruptions remain distinct.
    $row = [null, true, -3, false, ...array_fill(0, 80, $a), $b, $b, $nul, $nul, 0, $a];
    $json = json_encode($row, JSON_THROW_ON_ERROR);
    foreach ([0, JSON_INVALID_UTF8_IGNORE, JSON_INVALID_UTF8_SUBSTITUTE] as $flags) {
        foreach (paths($json, $file, true, 511, $flags | JSON_THROW_ON_ERROR) as $decoded) {
            if ($decoded !== $row) {
                throw new RuntimeException('Changed a trailing string');
            }
            if ($flags === 0 && (refcount($decoded[4]) < refcount($decoded[89]) + 10
                || refcount($decoded[84]) <= refcount($decoded[89])
                || refcount($decoded[86]) <= refcount($decoded[89]))) {
                throw new RuntimeException('Lost trailing string sharing');
            }
            $decoded[4][0] = 'X';
            if ($decoded[5] !== $a || $decoded[84] !== $b || $decoded[86] !== $nul) {
                throw new RuntimeException('Changed a sibling string');
            }
        }
    }
    // Exercise both sanitizer instantiations on malformed strings in a
    // direct-fill column and one level deeper in the generic fallback.
    foreach (['[null,true,-3,false,' . str_repeat('null,', 12) . '"bad' . chr(255) . '"]',
        '[null,true,-3,false,' . str_repeat('null,', 12) . '["bad' . chr(255) . '"]]'] as $json) {
        foreach ([JSON_INVALID_UTF8_IGNORE, JSON_INVALID_UTF8_SUBSTITUTE] as $flags) {
            $flags |= JSON_THROW_ON_ERROR;
            $want = json_decode($json, true, 511, $flags);
            foreach (paths($json, $file, true, 511, $flags) as $decoded) {
                if ($decoded !== $want) {
                    throw new RuntimeException('Changed malformed UTF-8 handling');
                }
            }
        }
    }

    // A flat empty container still needs one more level of depth.
    $json = '[null,true,-3,false,' . str_repeat('null,', 12) . '[]]';
    foreach ([0, JSON_INVALID_UTF8_IGNORE] as $flags) {
        file_put_contents($file, $json);
        $wrapped = '{"column":' . $json . '}';
        foreach ([
            fn() => fastjson_decode($json, true, 2, $flags),
            fn() => fastjson_file_decode($file, true, 2, $flags),
            fn() => fastjson_pointer_get($wrapped, '/column', true, 2, $flags),
            fn() => fastjson_merge_patch('{"column":[]}', $wrapped, true, 3, $flags),
        ] as $decode) {
            if ($decode() !== null || fastjson_last_error() !== JSON_ERROR_DEPTH) {
                throw new RuntimeException('Accepted a container past depth limit');
            }
        }
    }
    echo "$cases comparisons OK\n";
} finally {
    unlink($file);
}
?>
--EXPECT--
12960 comparisons OK
