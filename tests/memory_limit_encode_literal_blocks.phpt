--TEST--
Fastjson compact literal blocks stop at memory_limit without invoking later callbacks
--EXTENSIONS--
fastjson
--SKIPIF--
<?php require __DIR__ . '/memory_limit_skipif.inc'; ?>
--FILE--
<?php
require __DIR__ . '/memory_limit_child.inc';
memory_limit_child('$v=array_fill(0,65536,false); $a=array_fill(0,500,$v); $a[]=new class implements JsonSerializable { public function jsonSerialize(): mixed { echo "caught unexpected callback\n"; return null; } }; fastjson_encode($a);');
?>
--EXPECT--
OK
