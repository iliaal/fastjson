--TEST--
Encoding holds a lazy proxy's real instance when a nested callback resets the proxy
--EXTENSIONS--
fastjson
--SKIPIF--
<?php if (PHP_VERSION_ID < 80400) die('skip lazy objects need PHP 8.4'); ?>
--FILE--
<?php
final class Real { public $first; public $second; }
final class Nested { public int $a = 1; }
final class Resetter implements JsonSerializable {
    public function __construct(private Closure $reset) {}
    public function jsonSerialize(): mixed { ($this->reset)(); return 1; }
}

$class = new ReflectionClass(Real::class);
function proxy(ReflectionClass $class, Closure $first): Real {
    $proxy = null;
    $reset = function () use ($class, &$proxy) {
        $class->resetAsLazyProxy($proxy, fn() => new Real);
        $GLOBALS['fill'] = [new Real, new Real, new Real];
    };
    $proxy = $class->newLazyProxy(function () use ($first, $reset) {
        $real = new Real;
        $real->first = $first($reset);
        $real->second = str_repeat('s', 3);
        return $real;
    });
    return $proxy;
}

var_dump(fastjson_encode(proxy($class, fn($reset) => new Resetter($reset))));

// The scan after a hard error walks the same view.
$nested = fn($reset) => (new ReflectionClass(Nested::class))->newLazyGhost(
    function () use ($reset) { $reset(); });
var_dump(fastjson_encode([INF, proxy($class, $nested)]));
var_dump(fastjson_last_error() === FASTJSON_ERROR_INF_OR_NAN);
?>
--EXPECT--
string(26) "{"first":1,"second":"sss"}"
bool(false)
bool(true)
