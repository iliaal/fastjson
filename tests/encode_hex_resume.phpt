--TEST--
fastjson_encode: with JSON_HEX_* flags a string is copied up to its first escape and finished from there, as ext/json writes it
--EXTENSIONS--
fastjson
--FILE--
<?php

/* A call with JSON_HEX_* flags copies a string's leading bytes and stops at
 * the first one to escape. Compare strings that hold two special bytes, under
 * each combination of the four flags, with ext/json: as a list item after
 * another one, a member name, a value, and in fastjson_pointer_set(). */
$all = JSON_HEX_TAG | JSON_HEX_AMP | JSON_HEX_APOS | JSON_HEX_QUOT;
$special = ['<', '>', '&', "'", '"', '/', "\n", "\u{e9}", 'x'];
$checked = 0;
$diff = 0;

function same(string $what, $fj, $ej): void
{
    global $checked, $diff;
    $checked++;
    if ($fj !== $ej && $diff++ < 5) {
        printf("DIFF %s\n  fj=%s\n  ej=%s\n", $what,
            substr(var_export($fj, true), 0, 120), substr(var_export($ej, true), 0, 120));
    }
}

for ($f = 1; $f <= $all; $f++) {
    foreach ([6, 7, 8, 14, 15, 16, 22, 23, 24, 30, 31, 32, 33, 47] as $gap) {
        $list = [];
        $map = [];
        foreach ($special as $a) {
            foreach ($special as $b) {
                $list[] = str_repeat('k', $gap) . $a . 'mn' . $b;
                $list[] = $a . str_repeat('k', $gap) . $b;
                $list[] = 'k' . $a . str_repeat('m', $gap) . $b . 'n';
            }
        }
        foreach ($list as $s) {
            $map[$s] = $s;
        }
        $obj = (object) $map;
        $doc = json_encode($map + ['zz' => 0]);
        foreach ([0, JSON_PRETTY_PRINT, JSON_UNESCAPED_SLASHES | JSON_UNESCAPED_UNICODE] as $extra) {
            $flags = $f | $extra;
            same("list $flags/$gap", fastjson_encode($list, $flags), json_encode($list, $flags));
            same("map $flags/$gap", fastjson_encode($map, $flags), json_encode($map, $flags));
            same("object $flags/$gap", fastjson_encode($obj, $flags), json_encode($obj, $flags));
            same("numeric $flags/$gap", fastjson_encode($list, $flags | JSON_NUMERIC_CHECK),
                json_encode($list, $flags | JSON_NUMERIC_CHECK));
            same("pointer $flags/$gap", fastjson_pointer_set($doc, '/zz', $list, 512, $flags),
                json_encode($map + ['zz' => $list], $flags));
        }
    }
}

/* Each length to 40 without a byte to escape, and the empty string. */
for ($len = 0; $len <= 40; $len++) {
    $s = substr('abcdefghijklmnopqrstuvwxyz0123456789ABCDEFGH', 0, $len);
    same("clean $len", fastjson_encode([$s, $s, ['a' . $s => $s]], $all), json_encode([$s, $s, ['a' . $s => $s]], $all));
}

/* The buffer grows between the copied bytes and the rest at some of these
 * lengths, and must keep what was copied. */
for ($len = 150; $len <= 8300; $len += $len < 260 || $len > 8180 ? 1 : 97) {
    $s = str_repeat('q', $len) . "'" . str_repeat('r', 60);
    same("grow $len", fastjson_encode(['a', $s], $all), json_encode(['a', $s], $all));
    same("grow key $len", fastjson_encode([$s => 1], $all), json_encode([$s => 1], $all));
}

/* Malformed UTF-8 after the copied bytes and an escape. */
foreach (["abc'\xff", "abcdefghijklmnopq<\xc3", "abc\xff'", str_repeat('s', 3000) . "&\xe4\xb8"] as $s) {
    foreach ([0, JSON_PARTIAL_OUTPUT_ON_ERROR, JSON_INVALID_UTF8_IGNORE, JSON_INVALID_UTF8_SUBSTITUTE] as $extra) {
        foreach ([['a', $s, 'b'], ['a' => 1, $s => $s]] as $v) {
            same('malformed', fastjson_encode($v, $all | $extra), json_encode($v, $all | $extra));
            same('malformed error', fastjson_last_error(), json_last_error());
        }
    }
}
var_dump($checked, $diff);
?>
--EXPECT--
int(3813)
int(0)
