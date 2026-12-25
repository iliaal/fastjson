--TEST--
fastjson_encode: JSON_HEX_* output matches ext/json next to other escapes, at 2 KiB cuts, and for malformed UTF-8
--EXTENSIONS--
fastjson
--FILE--
<?php

/* A string that holds a byte an active JSON_HEX_* flag rewrites has a writer
 * of its own, which also writes the other escapes. Compare it with ext/json
 * as a value, as a key, and as a fastjson_pointer_set() replacement and
 * untouched member. */
$all = JSON_HEX_TAG | JSON_HEX_AMP | JSON_HEX_APOS | JSON_HEX_QUOT;
$raw = JSON_UNESCAPED_SLASHES | JSON_UNESCAPED_UNICODE;
$checked = 0;
$diff = 0;

function same(string $what, string $s, int $f): void
{
    global $checked, $diff;
    $native = json_encode($s, $f);
    $native_error = json_last_error();
    $pairs = [
        [fastjson_encode($s, $f), $native],
        [fastjson_last_error(), $native_error],
        [fastjson_encode([$s => 1], $f), json_encode([$s => 1], $f)],
    ];
    if ($native_error === 0) {
        $pairs[] = [fastjson_pointer_set('{"a":0}', '/a', $s, 512, $f),
                    json_encode(['a' => $s], $f)];
        $doc = json_encode(['a' => $s, 'b' => 0], $f & ~JSON_HEX_TAG & ~JSON_HEX_AMP & ~JSON_HEX_APOS & ~JSON_HEX_QUOT);
        $pairs[] = [fastjson_pointer_set($doc, '/b', 1, 512, $f),
                    json_encode(['a' => $s, 'b' => 1], $f)];
    }
    foreach ($pairs as $i => [$fj, $ej]) {
        $checked++;
        if ($fj !== $ej && $diff++ < 5) {
            printf("DIFF %s pair %d flags %d: %s\n", $what, $i, $f, substr(bin2hex($s), 0, 80));
        }
    }
}

/* Every ASCII byte beside a target and a non-ASCII run, under every
 * combination of the four flags. */
for ($c = 0; $c < 128; $c++) {
    $b = chr($c);
    for ($hex = 1; $hex <= $all; $hex++) {
        foreach ([0, JSON_UNESCAPED_SLASHES, JSON_UNESCAPED_UNICODE, $raw] as $extra) {
            same("byte $c", "<&'\"$b\u{e9}\u{4e2d}$b\u{1f600}x$b", $hex | $extra);
        }
    }
}

/* Every ASCII byte at every offset of a 16-byte block, and just past it. */
for ($c = 0; $c < 128; $c++) {
    for ($p = 0; $p <= 16; $p++) {
        $s = str_repeat('x', $p) . chr($c) . str_repeat('y', 16 - $p) . "'";
        same("offset $p", $s, JSON_HEX_APOS);
        same("offset $p", $s, $all | $raw);
    }
}

/* Longer strings are written up to 2,048 source bytes at a time. Place 1 to 4
 * byte characters before, across, and after the first cut. */
foreach (['<', "\n", "\u{e9}", "\u{4e2d}", "\u{1f600}"] as $ch) {
    for ($lead = 2042; $lead <= 2050; $lead++) {
        foreach (['', '&', str_repeat("'\u{e9}<", 1500)] as $tail) {
            $s = '>' . str_repeat('x', $lead - 1) . $ch . $tail;
            same("cut $lead", $s, $all);
            same("cut $lead", $s, $all | $raw);
        }
    }
}

/* Malformed UTF-8 beside a target byte. */
foreach (["\x80", "\xc3", "\xe4\xb8", "\xf0\x9f\x98", "\xed\xa0\x80", "\xc0\xaf", "\xff"] as $bad) {
    foreach (["<$bad", "$bad<", "<$bad<", '<' . str_repeat('x', 2047) . $bad . '<'] as $s) {
        foreach ([0, $raw, JSON_PARTIAL_OUTPUT_ON_ERROR, JSON_INVALID_UTF8_IGNORE,
                  JSON_INVALID_UTF8_SUBSTITUTE, JSON_INVALID_UTF8_SUBSTITUTE | $raw] as $extra) {
            same('malformed', $s, $all | $extra);
        }
    }
}
var_dump($checked, $diff);
?>
--EXPECT--
int(62182)
int(0)
