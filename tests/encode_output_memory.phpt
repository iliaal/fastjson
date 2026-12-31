--TEST--
fastjson_encode() and fastjson_pointer_set() results do not keep unused buffer capacity
--EXTENSIONS--
fastjson
--SKIPIF--
<?php
if (getenv('USE_ZEND_ALLOC') === '0' && !getenv('USE_TRACKED_ALLOC')) {
    die('skip memory_get_usage() reads 0 without the Zend allocator');
}
?>
--FILE--
<?php
/* An output buffer grows by whole 4 KiB pages past its first slot of 256
 * bytes. A result may hold that slot, or what a plain string of its length
 * takes, and nothing more. */
$checked = 0;
function check(string $what, callable $call, string $want): void
{
    global $checked;
    $len = strlen($want);
    $before = memory_get_usage();
    $plain = str_repeat('x', $len);
    $limit = max(256, memory_get_usage() - $before);
    unset($plain);
    $before = memory_get_usage();
    $got = $call();
    $used = memory_get_usage() - $before;
    $checked++;
    if ($got !== $want) {
        echo "$what: wrong output for $len bytes\n";
    }
    if ($used > $limit) {
        echo "$what: $len bytes of output hold $used, not $limit\n";
    }
}

/* Every length around the first slot, the largest small slot and one and two
 * pages. */
foreach ([[2, 700], [3030, 3090], [4040, 4110], [8130, 8210]] as [$from, $to]) {
    for ($len = $from; $len <= $to; $len++) {
        $value = str_repeat('a', $len - 2);
        check('encode', fn() => fastjson_encode($value), "\"$value\"");
        if ($len >= 8) {
            $value = str_repeat('a', $len - 8);
            check('set', fn() => fastjson_pointer_set('{"k":1}', '/k', $value),
                "{\"k\":\"$value\"}");
        }
    }
}

/* Escapes reserve room for the worst case, more than these 218 bytes. */
$value = str_repeat("\u{e9}", 36);
check('escapes', fn() => fastjson_encode($value), json_encode($value));

$rows = array_fill(0, 20, ['id' => 7, 'name' => 'widget', 'tags' => [1.5, null, true]]);
check('rows', fn() => fastjson_encode($rows), json_encode($rows));
check('pretty', fn() => fastjson_encode($rows, JSON_PRETTY_PRINT),
    json_encode($rows, JSON_PRETTY_PRINT));

/* Replacing the whole document returns the encoded value itself, and other
 * edits start from a buffer of the document's size. */
check('root', fn() => fastjson_pointer_set('[]', '', $rows), json_encode($rows));
$spaced = '{"k":' . str_repeat(' ', 3000000) . '1}';
check('spaced', fn() => fastjson_pointer_set($spaced, '/k', 2), '{"k":2}');

/* A float cast reads up to the terminating NUL, past which the digits of the
 * freed result remain. */
fastjson_encode(123456789.0);
var_dump((float) fastjson_encode(12345.0));

echo "checked $checked\n";
?>
--EXPECT--
float(12345)
checked 1823
