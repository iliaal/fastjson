--TEST--
Escaped string tails preserve key/value separators and per-caller error handling
--EXTENSIONS--
fastjson
--FILE--
<?php
function check($actual, $expected, string $label): void {
    if ($actual !== $expected) {
        echo "FAIL $label\n";
        exit(1);
    }
}
$file = tempnam(sys_get_temp_dir(), 'fj-tail-');
try {
    $flagsList = [0, JSON_PRETTY_PRINT, JSON_UNESCAPED_SLASHES | JSON_UNESCAPED_UNICODE,
        JSON_HEX_TAG | JSON_HEX_AMP | JSON_HEX_APOS | JSON_HEX_QUOT,
        JSON_HEX_QUOT | JSON_PRETTY_PRINT];
    foreach ([1, 15, 16, 31, 127, 223, 224, 4095, 8191, 8192] as $n) {
        foreach (["\n/", "\"<&", "'\t", "é/", "\u{1f642}"] as $tail) {
            $s = str_repeat('p', $n) . $tail;
            $original = (object) ['first' => ['v', $s], $s => $s, 'edit' => 0, 'last' => $s];
            $edited = clone $original;
            $edited->edit = ['k' . $s => $s];
            $doc = json_encode($original, JSON_UNESCAPED_UNICODE | JSON_UNESCAPED_SLASHES);
            foreach ($flagsList as $flags) {
                $want = json_encode($edited, $flags);
                check(fastjson_encode($edited, $flags), $want, 'encode');
                check(fastjson_file_encode($file, $edited, $flags), true, 'file encode');
                check(file_get_contents($file), $want, 'file bytes');
                check(fastjson_pointer_set($doc, '/edit', $edited->edit, 512, $flags), $want, 'splice');
            }
        }
    }

    foreach (["abc/\xff", "abc<\xc3", str_repeat('x', 224) . "\"\xe4\xb8"] as $bad) {
        foreach ([0, JSON_PARTIAL_OUTPUT_ON_ERROR, JSON_INVALID_UTF8_IGNORE,
                  JSON_INVALID_UTF8_SUBSTITUTE] as $repair) {
            foreach ([0, JSON_HEX_QUOT | JSON_HEX_TAG | JSON_PRETTY_PRINT] as $format) {
                $flags = $repair | $format;
                $value = ['before' => 1, 'nested' => [$bad => $bad, 'after' => 2]];
                $want = json_encode($value, $flags);
                $error = json_last_error();
                check(fastjson_encode($value, $flags), $want, 'malformed encode');
                check(fastjson_last_error(), $error, 'encode error');
                file_put_contents($file, 'untouched');
                check(fastjson_file_encode($file, $value, $flags), $want !== false, 'malformed file');
                check(fastjson_last_error(), $error, 'file error');
                check(file_get_contents($file), $want === false ? 'untouched' : $want, 'file rollback');
                if ($repair !== JSON_PARTIAL_OUTPUT_ON_ERROR) {
                    $doc = '{"before":1,"edit":0,"after":2}';
                    $wanted = json_encode(['before' => 1, 'edit' => $value, 'after' => 2], $flags);
                    check(fastjson_pointer_set($doc, '/edit', $value, 512, $flags), $wanted, 'malformed replacement');
                    check(fastjson_last_error(), $error, 'replacement error');
                }
            }
        }
    }
} finally {
    unlink($file);
}
echo "OK\n";
?>
--EXPECT--
OK
