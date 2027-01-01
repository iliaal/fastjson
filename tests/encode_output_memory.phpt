--TEST--
fastjson_encode() and fastjson_pointer_set() results do not keep whole unused buffer pages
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
/* An output buffer starts in a 256-byte slot and then grows by whole 4 KiB
 * pages. A result may keep that slot, or the pages its own length needs,
 * and nothing more: pages its last reservation did not use are given back. */
$checked = 0;
/* A debug build adds a header of three pointers and two 32-bit line numbers
 * to each block. */
const OVERHEAD = PHP_DEBUG ? (PHP_INT_SIZE === 8 ? 32 : 24) : 0;
function pages(int $len): int
{
    return ($len + 25 + OVERHEAD + 4095) & ~4095;
}
function check(string $what, callable $call, string $want, bool $exact = false): void
{
    global $checked;
    $len = strlen($want);
    $limit = $len <= 231 ? 4096 : pages($len);
    /* Without the Zend allocator a result holds the bytes asked for, so
     * only the limit applies. */
    $exact = $exact && getenv('USE_ZEND_ALLOC') !== '0';
    $before = memory_get_usage();
    $got = $call();
    $used = memory_get_usage() - $before;
    $checked++;
    if ($got !== $want) {
        echo "$what: wrong output for $len bytes\n";
    }
    if ($used > $limit || ($exact && $used !== $limit)) {
        echo "$what: $len bytes of output hold $used, not $limit\n";
    }
}

/* Every length around the first slot, the largest small slot, the first
 * page edges and the last page edge of a run below 2 MiB. */
$ranges = [[2, 700], [3030, 3090], [4040, 4110], [8130, 8210], [12250, 12300],
           [2088900, 2088980]];
foreach ($ranges as [$from, $to]) {
    for ($len = $from; $len <= $to; $len++) {
        $value = str_repeat('a', $len - 2);
        check('encode', fn() => fastjson_encode($value), "\"$value\"");
        if ($len >= 8) {
            $value = str_repeat('a', $len - 8);
            check('set', fn() => fastjson_pointer_set('{"k":1}', '/k', $value),
                "{\"k\":\"$value\"}", $len > 231);
        }
    }
}

/* Escapes reserve room for the worst case, which past one page leaves whole
 * pages unused. */
$value = str_repeat("\u{e9}", 36);
check('short escapes', fn() => fastjson_encode($value), json_encode($value));
$value = str_repeat("caf\u{e9} \u{65e5}\u{672c} ", 5000);
check('unicode', fn() => fastjson_encode($value), json_encode($value), true);
check('unescaped', fn() => fastjson_encode($value, JSON_UNESCAPED_UNICODE),
    json_encode($value, JSON_UNESCAPED_UNICODE), true);
$value = str_repeat("line \"q\"\n\\path/", 5000);
check('escapes', fn() => fastjson_encode($value), json_encode($value), true);
$flags = JSON_HEX_TAG | JSON_HEX_AMP | JSON_HEX_APOS | JSON_HEX_QUOT;
check('hex', fn() => fastjson_encode($value, $flags), json_encode($value, $flags), true);

$rows = array_fill(0, 2000, ['id' => 7, 'name' => 'widget', 'tags' => [1.5, null, true]]);
check('rows', fn() => fastjson_encode($rows), json_encode($rows));
check('pretty', fn() => fastjson_encode($rows, JSON_PRETTY_PRINT),
    json_encode($rows, JSON_PRETTY_PRINT), true);

/* Replacing the whole document returns the encoded value itself, and other
 * edits start from a buffer of the document's size. */
check('root', fn() => fastjson_pointer_set('[]', '', $rows), json_encode($rows));
$doc = json_encode(['rows' => $rows, 'n' => 1]);
check('shrink', fn() => fastjson_pointer_set($doc, '/rows', []), '{"rows":[],"n":1}');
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
checked 2092
