--TEST--
fastjson_last_error_pos/info: errors without a source position report -1 / 0 / 0
--EXTENSIONS--
fastjson
--FILE--
<?php

// Seed a parse error with a real location first, so each case below has to
// clear it rather than leave a stale position behind.
function seed(): void {
    fastjson_decode("[\n  1,\n  @]");
    $i = fastjson_last_error_info();
    if ($i['pos'] < 0 || $i['line'] !== 3) {
        echo "seed failed\n";
    }
}

$cases = [
    'invalid property name' => fn() => fastjson_decode('{"\u0000a":1}', false),
    'pointer_get duplicate' => fn() => fastjson_pointer_get('{"a":1,"a":2}', '/a'),
    'pointer_exists duplicate' => fn() => fastjson_pointer_exists('{"a":1,"a":2}', '/a'),
    'pointer_set duplicate' => fn() => fastjson_pointer_set('{"a":1,"a":2}', '/a', 3),
    'pointer_set not settable' => fn() => fastjson_pointer_set('[1]', '/1', 3),
];

foreach ($cases as $name => $call) {
    seed();
    $call();
    $i = fastjson_last_error_info();
    printf("%s: code=%d pos=%d line=%d col=%d getter=%d\n", $name,
        $i['code'], $i['pos'], $i['line'], $i['col'], fastjson_last_error_pos());
}
?>
--EXPECT--
invalid property name: code=9 pos=-1 line=0 col=0 getter=-1
pointer_get duplicate: code=4 pos=-1 line=0 col=0 getter=-1
pointer_exists duplicate: code=4 pos=-1 line=0 col=0 getter=-1
pointer_set duplicate: code=4 pos=-1 line=0 col=0 getter=-1
pointer_set not settable: code=4 pos=-1 line=0 col=0 getter=-1
