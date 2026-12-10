--TEST--
fastjson_encode: JSON_HEX_* escapes a target byte at every position of short and SIMD-length strings
--EXTENSIONS--
fastjson
--FILE--
<?php

/* The JSON_HEX_* rewrite is skipped for strings whose source holds no byte
 * an active flag rewrites. Put each such byte at every position of strings
 * of 1..48 characters (short tail, one and several 16-byte blocks) made of
 * clean ASCII or led by a non-ASCII byte, and compare values, keys,
 * fastjson_pointer_set() replacements, and the untouched members it re-emits
 * with ext/json. Then do the same for strings with invalid UTF-8 under
 * JSON_INVALID_UTF8_* and for 100,000-byte strings. */

$targets = ['<', '>', '&', "'", '"'];
$flags = [
    'TAG'  => JSON_HEX_TAG,
    'AMP'  => JSON_HEX_AMP,
    'APOS' => JSON_HEX_APOS,
    'QUOT' => JSON_HEX_QUOT,
    'ALL'  => JSON_HEX_TAG | JSON_HEX_AMP | JSON_HEX_APOS | JSON_HEX_QUOT,
];
$checked = 0;
$diff = 0;
foreach ([ 'x', "\u{e9}" ] as $lead) {
    foreach ($targets as $t) {
        for ($len = 1; $len <= 48; $len++) {
            for ($p = 0; $p < $len; $p++) {
                $chars = array_merge([$lead], array_fill(0, $len - 1, 'x'));
                $chars[$p] = $t;
                $s = implode('', $chars);
                foreach ($flags as $name => $f) {
                    $pairs = [
                        [fastjson_encode($s, $f), json_encode($s, $f)],
                        [fastjson_encode([$s => 1], $f), json_encode([$s => 1], $f)],
                        [fastjson_pointer_set('{"a":0}', '/a', $s, 512, $f),
                         json_encode(['a' => $s], $f)],
                        [fastjson_pointer_set(json_encode([$s => $s, 'b' => 0]), '/b', 1, 512, $f),
                         json_encode([$s => $s, 'b' => 1], $f)],
                    ];
                    foreach ($pairs as $i => [$fj, $ej]) {
                        $checked++;
                        if ($fj !== $ej && $diff++ < 5) {
                            printf("DIFF %s %d len=%d pos=%d %s\n  fj=%s\n  ej=%s\n",
                                $name, $i, $len, $p, var_export($s, true),
                                var_export($fj, true), var_export($ej, true));
                        }
                    }
                }
            }
        }
    }
}

/* Strings that take the sanitizing and large-string writers. */
foreach ($targets as $t) {
    foreach ($flags as $name => $f) {
        $bad = "\xff" . $t . 'x';
        $big = str_repeat('x', 100000) . $t;
        $pairs = [
            [fastjson_encode($bad, $f | JSON_INVALID_UTF8_SUBSTITUTE),
             json_encode($bad, $f | JSON_INVALID_UTF8_SUBSTITUTE)],
            [fastjson_encode([$bad => $bad], $f | JSON_INVALID_UTF8_IGNORE),
             json_encode([$bad => $bad], $f | JSON_INVALID_UTF8_IGNORE)],
            [fastjson_encode($big, $f), json_encode($big, $f)],
            [fastjson_pointer_set(json_encode(['a' => $big, 'b' => 0]), '/b', 1, 512, $f),
             json_encode(['a' => $big, 'b' => 1], $f)],
        ];
        foreach ($pairs as $i => [$fj, $ej]) {
            $checked++;
            if ($fj !== $ej && $diff++ < 5) {
                printf("DIFF %s writer %d target %s\n", $name, $i, var_export($t, true));
            }
        }
    }
}
var_dump($checked, $diff);
?>
--EXPECT--
int(235300)
int(0)
