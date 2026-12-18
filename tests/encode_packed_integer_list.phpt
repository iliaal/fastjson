--TEST--
Fastjson compact packed integer lists preserve native bytes and mixed-value handling
--EXTENSIONS--
fastjson
--FILE--
<?php
$value = PHP_INT_MIN;
$marker = new class implements JsonSerializable {
    public int $calls = 0;
    public function jsonSerialize(): mixed {
        ++$this->calls;
        return ['seen' => $this->calls];
    }
};
$items = [1, &$value, PHP_INT_MAX, -1, 0, 1.5, '03', $marker, [5, -12], 99];
$expected = [1, PHP_INT_MIN, PHP_INT_MAX, -1, 0, 1.5, '03', ['seen' => 1], [5, -12], 99];
var_dump(fastjson_encode($items) === json_encode($expected));
var_dump($marker->calls === 1);
$value = 42;
$expected[1] = 42;
$expected[7]['seen'] = 2;
var_dump(fastjson_encode($items, JSON_PRETTY_PRINT) === json_encode($expected, JSON_PRETTY_PRINT));
$expected[7]['seen'] = 3;
var_dump(fastjson_encode($items, JSON_FORCE_OBJECT) === json_encode($expected, JSON_FORCE_OBJECT));
$expected[7]['seen'] = 4;
var_dump(fastjson_encode($items, JSON_NUMERIC_CHECK) === json_encode($expected, JSON_NUMERIC_CHECK));
$expected[7]['seen'] = 5;
$path = tempnam(sys_get_temp_dir(), 'fastjson-');
try {
    var_dump(fastjson_file_encode($path, $items) && file_get_contents($path) === json_encode($expected));
} finally {
    unlink($path);
}

$hole = [10, 20, 30];
unset($hole[1]);
var_dump(fastjson_encode($hole) === json_encode($hole));
$hole[1] = 20;
var_dump(fastjson_encode($hole) === json_encode($hole));
/* Cross the writer's buffer-growth boundaries with a sign, a literal,
 * a full-width integer and another integer immediately after it. */
$long = array_merge(array_fill(0, 511, -12345), [true, PHP_INT_MIN, 7]);
$expectedLong = json_encode($long);
var_dump(fastjson_encode($long) === $expectedLong);
var_dump(fastjson_pointer_set('{"values":null}', '/values', $long)
    === '{"values":' . $expectedLong . '}');
?>
--EXPECT--
bool(true)
bool(true)
bool(true)
bool(true)
bool(true)
bool(true)
bool(true)
bool(true)
bool(true)
bool(true)
