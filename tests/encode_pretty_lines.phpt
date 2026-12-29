--TEST--
Fastjson's pretty output breaks and indents lines like json_encode() at 15 nesting levels
--EXTENSIONS--
fastjson
json
--FILE--
<?php
class Dto
{
    public int $unset;
    private int $hidden = 1;

    public function __construct(public mixed $a, public mixed $b) {}
}

class HiddenOnly
{
    private int $hidden = 1;
}

$checked = 0;

function same(string $what, mixed $got, mixed $want): void
{
    global $checked;
    if ($got !== $want) {
        printf("%s\n got %s\nwant %s\n", $what, var_export($got, true), var_export($want, true));
        exit(1);
    }
    $checked++;
}

/* A container around $value, which comes first or second. */
function wrap(int $kind, mixed $value): mixed
{
    return match ($kind) {
        0 => [$value],
        1 => [1, $value, 2],
        2 => ['k' => $value],
        3 => ['k' => 'v', 7 => $value],
        4 => new Dto($value, null),
        5 => new Dto('x', $value),
        6 => (object) ['p' => true, 'q' => $value],
        7 => new ArrayObject(['p' => $value, 'q' => 1.5]),
    };
}

$leaves = [
    'items' => [1, 'two', null, 3.5, [], new stdClass, new HiddenOnly],
    'scalar' => 42,
    'malformed' => ["\xff", 'k' => NAN],
];
$flagSets = [
    JSON_PRETTY_PRINT,
    JSON_PRETTY_PRINT | JSON_FORCE_OBJECT,
    JSON_PRETTY_PRINT | JSON_NUMERIC_CHECK,
    JSON_PRETTY_PRINT | JSON_PARTIAL_OUTPUT_ON_ERROR,
];

/* Levels 0 to 14: the fixed-size copies end at 3 and 11. */
foreach ($leaves as $name => $leaf) {
    for ($kind = 0; $kind < 8; $kind++) {
        $value = $leaf;
        for ($level = 0; $level <= 14; $level++) {
            foreach ($flagSets as $flags) {
                same("$name, kind $kind, level $level, flags $flags",
                    fastjson_encode($value, $flags), json_encode($value, $flags));
            }
            $value = wrap($kind, $value);
        }
    }
}

/* fastjson_pointer_set(): the new value and the members it copies. */
for ($level = 0; $level <= 14; $level++) {
    $old = ['a' => [1, ['b' => 2, 'c' => []]], 'set' => 0, 'z' => ['y', new stdClass]];
    $new = array_replace($old, ['set' => ['n' => [1, 2]]]);
    $added = $old + ['add' => ['deep' => 'er']];
    $item = $old;
    $item['a'][1] = 'item';
    $path = '';
    for ($i = 0; $i < $level; $i++) {
        [$old, $new, $added, $item] = [['l' => $old], ['l' => $new], ['l' => $added], ['l' => $item]];
        $path .= '/l';
    }
    $json = json_encode($old);
    $flags = JSON_PRETTY_PRINT;
    same("set, level $level", fastjson_pointer_set($json, "$path/set", ['n' => [1, 2]], 512, $flags),
        json_encode($new, $flags));
    same("add, level $level", fastjson_pointer_set($json, "$path/add/deep", 'er', 512, $flags),
        json_encode($added, $flags));
    same("item, level $level", fastjson_pointer_set($json, "$path/a/1", 'item', 512, $flags),
        json_encode($item, $flags));
}

/* Strings of many lengths, so that some lines start in a nearly full buffer. */
foreach ([0, 3, 4, 11, 12] as $level) {
    foreach ([[0, 300], [3500, 4200]] as [$from, $to]) {
        for ($len = $from; $len <= $to; $len++) {
            $value = [str_repeat('x', $len), [], 'y'];
            for ($i = 0; $i < $level; $i++) {
                $value = [$value];
            }
            same("level $level, $len bytes before", fastjson_encode($value, JSON_PRETTY_PRINT),
                json_encode($value, JSON_PRETTY_PRINT));
        }
    }
}

echo $checked, " documents match\n";
?>
--EXPECT--
6495 documents match
