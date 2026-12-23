--TEST--
fastjson frameless calls keep argument values while another argument's coercion reassigns the variable
--EXTENSIONS--
fastjson
--FILE--
<?php
function reassign(): void {
    $GLOBALS['json'] = null;
    $GLOBALS['fill'] = str_repeat('Z', 5000);
}
final class Reassigner {
    public function __construct(private string $s) {}
    public function __toString(): string { reassign(); return $this->s; }
}
set_error_handler(function (int $no, string $msg): bool { reassign(); return true; });

$doc = '{"a":"' . str_repeat('y', 4980) . '"}';
$pointer = new Reassigner('/a');
$patch = new Reassigner('{"b":1}');

$json = $doc . ' ';
var_dump(fastjson_validate($json, 12.5));
$json = $doc . ' ';
var_dump(fastjson_validate($json, 12.5, 0));
$json = $doc . ' ';
var_dump(fastjson_pointer_get($json, $pointer) === str_repeat('y', 4980));
$json = $doc . ' ';
var_dump(fastjson_pointer_get($json, $pointer, true) === str_repeat('y', 4980));
$json = $doc . ' ';
var_dump(fastjson_pointer_exists($json, $pointer));
$json = $doc . ' ';
var_dump(fastjson_pointer_exists($json, '/a', 0.5));
$json = $doc . ' ';
var_dump(fastjson_merge_patch($json, $patch)?->b);
$json = $doc . ' ';
var_dump(fastjson_merge_patch($json, $patch, true)['b'] ?? null);
var_dump($json);
// NAN coerced to bool warns from PHP 8.5 on, which runs the error handler.
$json = $doc . ' ';
var_dump(fastjson_decode($json, NAN)['a'] === str_repeat('y', 4980));
$json = $doc . ' ';
var_dump(fastjson_pointer_get($json, '/a', NAN) === str_repeat('y', 4980));
$json = $doc . ' ';
var_dump(fastjson_validate($json, 512, 0.5));
?>
--EXPECT--
bool(true)
bool(true)
bool(true)
bool(true)
bool(true)
bool(true)
int(1)
int(1)
NULL
bool(true)
bool(true)
bool(true)
