--TEST--
Fastjson batches only complete compact null/Boolean blocks and preserves mixed tails
--EXTENSIONS--
fastjson
--FILE--
<?php
function checkBlock(bool $ok): void {
    if (!$ok) throw new RuntimeException('literal block mismatch');
}
foreach ([0,1,63,64,65,127,128,129,191,192,193,1024] as $n) {
    foreach ([null,true,false] as $literal) {
        $v = array_fill(0,$n,$literal);
        checkBlock(fastjson_encode($v) === json_encode($v));
    }
    $v = [];
    for ($i=0;$i<$n;$i++) $v[] = [null,true,false][$i%3];
    foreach ([0,JSON_PRETTY_PRINT,JSON_FORCE_OBJECT,JSON_NUMERIC_CHECK,JSON_THROW_ON_ERROR] as $flags) {
        checkBlock(fastjson_encode($v,$flags) === json_encode($v,$flags));
        checkBlock(fastjson_encode(['availability'=>$v],$flags) === json_encode(['availability'=>$v],$flags));
    }
    foreach (array_unique([0,1,63,64,65,$n-2,$n-1]) as $pos) {
        if ($pos < 0 || $pos >= $n) continue;
        foreach ([7,1.25,'03',[],['status'=>false],new stdClass] as $other) {
            $mixed = $v; $mixed[$pos]=$other;
            checkBlock(fastjson_encode($mixed) === json_encode($mixed));
        }
        $hole=$v; unset($hole[$pos]);
        checkBlock(fastjson_encode($hole) === json_encode($hole));
        $ref=false; $mixed=$v; $mixed[$pos]=&$ref;
        checkBlock(fastjson_encode($mixed) === json_encode($mixed));
        $ref=null;
        checkBlock(fastjson_encode($mixed) === json_encode($mixed));
    }
}
$marker = new class implements JsonSerializable {
    public int $calls=0;
    public function jsonSerialize(): mixed { return ['call'=>++$this->calls]; }
};
$v=array_fill(0,193,true);$v[128]=$marker;
$expected=$v;$expected[128]=['call'=>1];
checkBlock(fastjson_encode($v) === json_encode($expected) && $marker->calls===1);
$expected[128]=['call'=>2];
checkBlock(fastjson_pointer_set('{"availability":null}','/availability',$v)
    === json_encode(['availability'=>$expected]) && $marker->calls===2);
$path=tempnam(sys_get_temp_dir(),'fastjson-');
try {
    $expected[128]=['call'=>3];
    checkBlock(fastjson_file_encode($path,$v) && file_get_contents($path)===json_encode($expected) && $marker->calls===3);
} finally { unlink($path); }
echo "OK\n";
?>
--EXPECT--
OK
