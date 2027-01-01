--TEST--
Fastjson's escape writers stay inside the string limit and store no stale stack bytes
--SKIPIF--
<?php
foreach (['cc', 'gcc', 'clang'] as $candidate) {
    if (trim((string) @shell_exec("command -v $candidate 2>/dev/null")) !== '') {
        return;
    }
}
die('skip no C compiler available');
?>
--FILE--
<?php
/* Neither fault shows from PHP: one needs a buffer near ZSTR_MAX_LEN, the
 * other leaves its bytes after the string's end. This compiles the shipped
 * functions into tests/native/escape_tail_bounds.c, as
 * validate_stack_growth_guard.phpt does for push_ctn. */
$cc = null;
foreach (['cc', 'gcc', 'clang'] as $candidate) {
    if (trim((string) @shell_exec("command -v $candidate 2>/dev/null")) !== '') {
        $cc = $candidate;
        break;
    }
}

$root = dirname(__DIR__);
function lift(string $file, string $pattern): string {
    global $root;
    if (!preg_match($pattern, file_get_contents("$root/$file"), $m)) {
        echo "$pattern not found in $file\n";
        exit(1);
    }
    return $m[0] . "\n";
}
$source = strtr(file_get_contents(__DIR__ . '/native/escape_tail_bounds.c'), [
    "\nLIFTED_SIZE_MACRO\n" => "\n" . lift('fastjson_internal.h', '/^#define FASTJSON_STRING_REST_SIZE\(.*$/m'),
    "\nLIFTED_TAIL_WRITER\n" => "\n" . lift('fastjson_internal.h', '/^static zend_always_inline fj_string_size_status fastjson_write_escaped_string_tail\(.*?^\}$/ms'),
    "\nLIFTED_CHUNK_WRITER\n" => "\n" . lift('fastjson.c', '/^static fj_string_size_status fastjson_write_json_string_chunked\(.*?^\}$/ms'),
    "\nLIFTED_HEX_WRITER\n" => "\n" . lift('fastjson.c', '/^fj_string_size_status fastjson_write_hex_json_string\(.*?^\}$/ms'),
    "\nLIFTED_LARGE_WRITER\n" => "\n" . lift('fastjson.c', '/^fj_string_size_status fastjson_write_large_json_string\(.*?^\}$/ms'),
    "\nLIFTED_ESCAPE_WRITER\n" => "\n" . lift('fastjson.c', '/^static zend_always_inline __m128i fj_load_short\(.*?^\}$/ms')
        . lift('fastjson.c', '/^char \*fastjson_write_ascii_escapes\(.*?^\}$/ms'),
]);

$base = sys_get_temp_dir() . '/fj_escape_tail_' . getmypid();
file_put_contents("$base.c", $source);
exec(escapeshellarg($cc) . ' -std=gnu99 -O2 -o ' . escapeshellarg($base) . ' '
    . escapeshellarg("$base.c") . ' 2>&1', $lines, $code);
if ($code === 0) {
    exec(escapeshellarg($base) . ' 2>&1', $lines, $code);
}
echo implode("\n", $lines), "\nexit $code\n";
@unlink("$base.c");
@unlink($base);
?>
--EXPECTREGEX--
[1-9]\d* checks, 0 failures
exit 0
