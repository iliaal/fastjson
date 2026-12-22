--TEST--
fastjson_pointer_set: untouched keys, strings and scalars keep their bytes and separators
--EXTENSIONS--
fastjson
--INI--
serialize_precision=-1
--FILE--
<?php
/* The lengths straddle the edges of the string writer: 4, 8 and 16 bytes for
 * the fixed-size copies and 8192 bytes for the sized writer. json_encode() of
 * the edited value is the oracle. */
$fills = [
    'clean'         => fn(int $n) => str_repeat('a', $n),
    'slash first'   => fn(int $n) => $n ? '/' . str_repeat('a', $n - 1) : '',
    'slash last'    => fn(int $n) => $n ? str_repeat('a', $n - 1) . '/' : '',
    'utf8 last'     => fn(int $n) => $n > 1 ? str_repeat('a', $n - 2) . 'é' : '',
    'quote last'    => fn(int $n) => $n ? str_repeat('a', $n - 1) . '"' : '',
    'newline first' => fn(int $n) => $n ? "\n" . str_repeat('a', $n - 1) : '',
    'hex chars'     => fn(int $n) => substr(str_repeat("<&'>", intdiv($n, 4) + 1), 0, $n),
];
$formats = [
    0,
    JSON_UNESCAPED_SLASHES,
    JSON_UNESCAPED_UNICODE,
    JSON_UNESCAPED_SLASHES | JSON_UNESCAPED_UNICODE,
    JSON_PRETTY_PRINT,
    JSON_PRETTY_PRINT | JSON_UNESCAPED_SLASHES | JSON_UNESCAPED_UNICODE,
    JSON_HEX_TAG | JSON_HEX_AMP | JSON_HEX_APOS | JSON_HEX_QUOT,
    JSON_HEX_TAG | JSON_UNESCAPED_SLASHES | JSON_UNESCAPED_UNICODE,
];
$lengths = [0, 1, 2, 3, 4, 5, 7, 8, 9, 15, 16, 17, 80, 8191, 8192, 8193];
$checked = 0;
foreach ($fills as $name => $fill) {
    foreach ($lengths as $n) {
        $s = $fill($n);
        $list = [$s, $s, null, true, false, 0, -7, 1.5, $s, [], [$s], ['k' . $s => $s], $s];
        $doc = (object) [
            'first' . $s => $s,
            'edit' => ['old', $s, null, true, false, 12, $s],
            'list' => $list,
            'on' . $s => ['null' => null, 'yes' => true, 'n' => 3, $s . 'k' => $s],
        ];
        $edited = clone $doc;
        $edited->edit[1] = 'new';
        // Source text without and with escaped slashes and characters.
        foreach ([JSON_UNESCAPED_SLASHES | JSON_UNESCAPED_UNICODE, 0] as $source) {
            $json = json_encode($doc, $source);
            foreach ($formats as $flags) {
                $got = fastjson_pointer_set($json, '/edit/1', 'new', 512, $flags);
                $want = json_encode($edited, $flags);
                if ($got !== $want) {
                    echo "FAIL $name length=$n source=$source flags=$flags\n" . substr($got, 0, 200) . "\n" . substr($want, 0, 200) . "\n";
                    exit(1);
                }
                $checked++;
            }
        }
    }
}
var_dump($checked === count($fills) * count($lengths) * 2 * count($formats));
?>
--EXPECT--
bool(true)
