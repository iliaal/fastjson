--TEST--
Error line and column count bytes after an accepted invalid UTF-8 lead byte
--EXTENSIONS--
fastjson
--FILE--
<?php

function show(string $name): void {
    $i = fastjson_last_error_info();
    echo "$name pos={$i['pos']} line={$i['line']} col={$i['col']}\n";
}

fastjson_decode("[\"\xF0\",\n\n x]", null, 512, JSON_INVALID_UTF8_IGNORE);
show('newlines');
fastjson_validate("[\"\xF0\",\n\n x]", 512, JSON_INVALID_UTF8_IGNORE);
show('validate');
fastjson_decode("[\"é\", \"\xE0\", x]", null, 512, JSON_INVALID_UTF8_SUBSTITUTE);
show('columns');
fastjson_decode("// \xF0\n\nx", null, 512, FASTJSON_DECODE_RELAXED);
show('comment');
?>
--EXPECT--
newlines pos=8 line=3 col=2
validate pos=8 line=3 col=2
columns pos=12 line=1 col=12
comment pos=6 line=3 col=1
