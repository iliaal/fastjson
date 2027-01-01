--TEST--
String repair and escaping stop at the memory limit without losing shutdown
--EXTENSIONS--
fastjson
--SKIPIF--
<?php require __DIR__ . '/memory_limit_skipif.inc'; ?>
--FILE--
<?php
require __DIR__ . '/memory_limit_child.inc';

/* Every child prints ready only after constructing the input, so an OOM
 * during fixture construction cannot pass these checks. */
$invalid = '$s = str_repeat("\\xff", 1 << 19); $f = JSON_INVALID_UTF8_SUBSTITUTE; echo "ready\n";';
memory_limit_child($invalid . 'fastjson_encode($s, $f);', 2, 'ready');
memory_limit_child($invalid . 'fastjson_encode([$s => 1], $f | JSON_THROW_ON_ERROR);', 2, 'ready');
memory_limit_child($invalid . 'fastjson_file_encode("php://memory", $s, $f);', 2, 'ready');
memory_limit_child($invalid . 'fastjson_pointer_set("{}", "/k", [$s], 512, $f);', 2, 'ready');
/* Direct scalar replacements use the separate sanitizer and immutable writer. */
memory_limit_child($invalid . 'fastjson_pointer_set("{}", "", $s, 512, $f);', 2, 'ready');
memory_limit_child($invalid . 'fastjson_pointer_set("{}", "/k", $s, 512, $f);', 2, 'ready');
memory_limit_child($invalid . 'fastjson_pointer_set("{}", "", $s, 512, $f);', 4, 'ready');
memory_limit_child($invalid . 'fastjson_pointer_set("{\\"k\\":1}", "/k", $s, 512, $f | JSON_THROW_ON_ERROR);', 4, 'ready');
/* The repair allocation alone exceeds the hard limit on the old path. */
memory_limit_child('$s = str_repeat("\\xff", 1 << 20); echo "ready\n"; fastjson_pointer_set("{}", "", $s, 512, JSON_INVALID_UTF8_SUBSTITUTE);', 2, 'ready');
/* With enough space for the sanitized copy, expanding that copy into
 * Unicode escapes must still stop before the hard limit. */
memory_limit_child($invalid . 'fastjson_encode($s, $f);', 4, 'ready');
/* Independent reserve failures: chunk growth, clean ASCII, prefix+tail,
 * and the two reserves of the exact-size writer for >= 8 MiB inputs. */
/* The chunked writer first reserves ~1 MiB, then expands the control
 * bytes to 6 MiB. Leave ample room for the fixture itself but not growth. */
memory_limit_child('$s = str_repeat("\\x01", 1 << 20); echo "ready\n"; fastjson_encode($s);', 4, 'ready');
memory_limit_child('$s = str_repeat("a", 1 << 20); echo "ready\n"; fastjson_encode($s);', 2, 'ready');
memory_limit_child('$s = str_repeat("a", (1 << 20) - 10) . str_repeat("\\n", 10); echo "ready\n"; fastjson_encode($s);', 2, 'ready');
memory_limit_child('$s = str_repeat("\\xff", 8 << 20); echo "ready\n"; fastjson_encode($s, JSON_INVALID_UTF8_SUBSTITUTE);', 12, 'ready');
memory_limit_child('$s = str_repeat("\\n", 8 << 20); echo "ready\n"; fastjson_encode($s);', 24, 'ready');
/* A single exact-output reserve can also cross the hard limit. */
memory_limit_child('$s = str_repeat("\\0", 8 << 20); echo "ready\n"; fastjson_encode($s);', 24, 'ready');
/* The read-side sanitizer serves object-key lookup and merge as well.
 * Use a missing key and a seeded error to detect a failed lookup that
 * accidentally clears throw-mode state while unwinding. */
$badKey = '$s = str_repeat("\\xff", 1 << 19); $doc = "{\"".$s."\":1,\"k\":2}"; unset($s); '
    . 'fastjson_decode("{\"x\":]"); $old = fastjson_last_error_info(); $ready = false; '
    . 'register_shutdown_function(static function () use (&$ready, $old) { '
    . 'echo $ready && fastjson_last_error_info() === $old ? "state preserved\n" : "wrong state\n"; }); '
    . '$f = JSON_INVALID_UTF8_SUBSTITUTE | JSON_THROW_ON_ERROR; $ready = true;';
memory_limit_child($badKey . 'fastjson_pointer_get($doc, "/missing", false, 512, $f);', 4, 'state preserved');
memory_limit_child($badKey . 'fastjson_pointer_exists($doc, "/missing", $f);', 4, 'state preserved');
memory_limit_child('$s = str_repeat("\\xff", 1 << 19); $doc = "{\"".$s."\":1,\"k\":2}"; unset($s); echo "ready\n"; fastjson_merge_patch("{}", $doc, true, 512, JSON_INVALID_UTF8_SUBSTITUTE);', 4, 'ready');
?>
--EXPECT--
OK
OK
OK
OK
OK
OK
OK
OK
OK
OK
OK
OK
OK
OK
OK
OK
OK
OK
OK
