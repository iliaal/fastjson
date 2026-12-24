--TEST--
Errors for input ending after a lone low surrogate or inside a leading comment
--EXTENSIONS--
fastjson
--FILE--
<?php

function show(): void {
    $i = fastjson_last_error_info();
    echo "{$i['code']} {$i['pos']} {$i['msg']}\n";
}

foreach (['"\\uDC00', '["\\uDC00\\u', '"\\uD800'] as $json) {
    fastjson_decode($json);
    show();
    fastjson_validate($json);
    show();
}

try {
    fastjson_decode('"\\uDC00', null, 512, JSON_THROW_ON_ERROR);
} catch (Exception $e) {
    echo $e->getCode(), ' ', $e->getMessage(), "\n";
}

fastjson_decode('/* a', null, 512, FASTJSON_DECODE_RELAXED);
show();
?>
--EXPECT--
5 1 invalid high surrogate in string
5 1 invalid high surrogate in string
5 2 invalid high surrogate in string
5 2 invalid high surrogate in string
4 7 unexpected end of data
4 7 unexpected end of data
5 invalid high surrogate in string
4 4 unexpected end of data
