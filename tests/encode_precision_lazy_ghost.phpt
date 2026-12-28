--TEST--
Encoding observes serialize_precision changes made by a lazy ghost initializer
--EXTENSIONS--
fastjson
--SKIPIF--
<?php if (PHP_VERSION_ID < 80400) die('skip lazy objects require PHP 8.4+'); ?>
--FILE--
<?php
class LazyQuote {
    public float $price = 123.4567;
    public string $tax = '1.23456';
}

function quoteValues(): array {
    ini_set('serialize_precision', '-1');
    $quote = (new ReflectionClass(LazyQuote::class))->newLazyGhost(function () {
        ini_set('serialize_precision', '3');
    });
    return [$quote, 123.4567];
}

foreach ([0, JSON_NUMERIC_CHECK, JSON_PRESERVE_ZERO_FRACTION] as $flags) {
    $expected = json_encode(quoteValues(), $flags);
    var_dump(fastjson_encode(quoteValues(), $flags) === $expected);
    var_dump(fastjson_pointer_set('{}', '', quoteValues(), 512, $flags) === $expected);
}
?>
--EXPECT--
bool(true)
bool(true)
bool(true)
bool(true)
bool(true)
bool(true)
