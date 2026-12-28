--TEST--
Fastjson writes strings with ASCII escapes like json_encode() at every block offset
--EXTENSIONS--
fastjson
json
--FILE--
<?php
$checked = 0;

function check(string $s, int $flags): void {
    global $checked;
    $want = json_encode([$s, [$s => 1]], $flags);
    $wantError = json_last_error();
    $got = fastjson_encode([$s, [$s => 1]], $flags);
    if ($got !== $want || fastjson_last_error() !== $wantError) {
        printf("encode, flags %d, bytes %s\n got %s\nwant %s\n", $flags, bin2hex($s),
            var_export($got, true), var_export($want, true));
        exit(1);
    }
    $set = fastjson_pointer_set('{"v":0}', '/v', $s, 512, $flags);
    $want = json_encode(['v' => $s], $flags);
    if ($set !== $want) {
        printf("pointer_set, flags %d, bytes %s\n got %s\nwant %s\n", $flags, bin2hex($s),
            var_export($set, true), var_export($want, true));
        exit(1);
    }
    $checked++;
}

$flagSets = [0, JSON_UNESCAPED_SLASHES, JSON_UNESCAPED_UNICODE,
    JSON_UNESCAPED_SLASHES | JSON_UNESCAPED_UNICODE];
$fill = 'abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789';

/* Each ASCII byte in the 40 bytes after an escape. */
foreach ($flagSets as $flags) {
    for ($c = 0; $c < 128; $c++) {
        check("\\" . chr($c), $flags);
        check("\\" . str_repeat(chr($c), 33), $flags);
        for ($len = 1; $len <= 40; $len += 3) {
            check("\\" . substr($fill, 0, $len - 1) . chr($c), $flags);
            check("\\" . chr($c) . substr($fill, 0, $len - 1), $flags);
        }
    }
    /* A newline and another escape, or UTF-8, valid and not, with 0 to 34
     * bytes before and between them. */
    foreach (['/', '"', "\n", "\x01", "\x1f", "\xc3\xa9", "\xf0\x9f\x98\x80", "\xff", "\xe2\x82"] as $b) {
        for ($i = 0; $i <= 34; $i++) {
            for ($j = 0; $j <= 34; $j += 1 + $i % 4) {
                check("\\" . substr($fill, 0, $i) . "\n" . substr($fill, 0, $j) . $b, $flags);
                check("\\" . substr($fill, 0, $i) . $b . substr($fill, 0, $j) . '/', $flags);
            }
        }
    }
}
echo $checked, " strings match\n";

/* Long strings are written in chunks, or from their first escape on. */
$rows = 0;
foreach ($flagSets as $flags) {
    foreach ([8191, 8192, 65535, 65536, 65537, 200000] as $len) {
        foreach (["said \"hi\"\n", "https://example.com/a/", "\x01", "tab\there \u{e9}, "] as $unit) {
            $s = substr(str_repeat($unit, intdiv($len, strlen($unit)) + 1), 0, $len - 8) . 'end' . "\n/ab\x1f";
            check($s, $flags);
            check(str_repeat('x', $len - 5) . $unit, $flags);
            $rows += 2;
        }
    }
}
echo $rows, " long strings match\n";
?>
--EXPECT--
62664 strings match
192 long strings match
