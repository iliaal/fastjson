--TEST--
fastjson_encode: an error inside an over-deep container wins over the depth error, as in json_encode
--EXTENSIONS--
fastjson
--FILE--
<?php

/* ext/json checks $depth when a container closes, so the first hard error
 * inside an over-deep container is reported instead of JSON_ERROR_DEPTH. */

enum Plain { case A; }

enum PlainSerializable implements JsonSerializable
{
    case A;
    public function jsonSerialize(): mixed { return 1; }
}

#[AllowDynamicProperties]
final class Dto
{
    public $name = "\xFF";
    private $hidden = "\xFF";
    public ?int $unset;
}

#[AllowDynamicProperties]
final class Hidden
{
    private $hidden = "\xFF";
}

#[AllowDynamicProperties]
final class Typed
{
    public ?int $unset;
}

final class ReturnsThis implements JsonSerializable
{
    public $name = "\xFF";
    public function jsonSerialize(): mixed { return $this; }
}

final class SerializesToOne implements JsonSerializable
{
    public $raw = "\xFF";
    public function jsonSerialize(): mixed { return 1; }
}

final class Wraps implements JsonSerializable
{
    public function __construct(private mixed $value) {}
    public function jsonSerialize(): mixed { return $this->value; }
}

$resource = fopen('php://memory', 'r');
$cyclic = [1];
$cyclic[1] = &$cyclic;
$hidden = new Hidden();
$hidden->extra = 1;
$dynamic = new Dto();
$dynamic->extra = 1;
$typed = new Typed();
$typed->extra = 1;

$cases = [
    'list utf8'             => [[["\xFF"]], 1, 0],
    'object utf8'           => [['a' => ["\xFF"]], 1, 0],
    'utf8 after scalars'    => [[[1, true, null, 1.5, "\xFF"]], 1, 0],
    'nested container first' => [[[[1], "\xFF"]], 1, 0],
    'utf8 before container' => [[["\xFF"], [1]], 1, 0],
    'empty array'           => [[[]], 1, 0],
    'nan only'              => [[[NAN]], 1, 0],
    'nan then utf8'         => [[[NAN, "\xFF"]], 1, 0],
    'resource'              => [[[$resource]], 1, 0],
    'non-backed enum'       => [[[Plain::A]], 1, 0],
    'recursion'             => [[$cyclic], 1, 0],
    'stdClass'              => [[(object)['a' => "\xFF"]], 1, 0],
    'declared props'        => [[new Dto()], 1, 0],
    'materialized props'    => [[$dynamic], 1, 0],
    'private prop skipped'  => [[$hidden], 1, 0],
    'unset typed prop'      => [[$typed], 1, 0],
    'jsonSerialize $this'   => [[new ReturnsThis()], 1, 0],
    'force object'          => [[["\xFF"]], 1, JSON_FORCE_OBJECT],
    'numeric check'         => [[["12", "\xFF"]], 1, JSON_NUMERIC_CHECK],
    'utf8 ignore'           => [[["\xFF"]], 1, JSON_INVALID_UTF8_IGNORE],
    'serializable enum'     => [[[PlainSerializable::A]], 1, 0],
    'serializable object'   => [[[new SerializesToOne()]], 1, 0],
    'INF before deep utf8'  => [[INF, [["\xFF"]]], 2, 0],
    'INF before deep object' => [[INF, [(object)['a' => "\xFF"]]], 2, 0],
];

foreach ($cases as $label => [$value, $depth, $flags]) {
    $native = json_encode($value, $flags, $depth);
    $nativeError = json_last_error();
    $fast = fastjson_encode($value, $flags, $depth);
    $fastError = fastjson_last_error();
    printf("%s: %d %s\n", $label, $fastError,
        $fast === $native && $fastError === $nativeError ? 'same' : 'DIFF');
}

/* A malformed member name: json_encode() stops at it from PHP 8.4.28, 8.5.13
 * and 8.6.0 on (php-src de6ffebd1a2); earlier releases keep walking, so a
 * later hard error or the depth error replaces it. */
$keyedCases = [
    'malformed key'            => [[["\xFF" => 1]], 1],
    'malformed key then utf8'  => [[["\xFF" => "\xFF"]], 1],
    'malformed key then nan'   => [[["\xFF" => NAN]], 1],
    'malformed key then deep'  => [[["\xFF" => [1]]], 1],
    'malformed key, valid key' => [[["\xFF" => 1, 'b' => 2]], 1],
    'malformed key deeper'     => [[['a' => ["\xFF" => 1]]], 1],
    'malformed key at depth 2' => [[['a' => ["\xFF" => 1]]], 2],
    'malformed key, resource'  => [[["\xFF" => 1, 'r' => $resource]], 1],
];
foreach ($keyedCases as $label => [$value, $depth]) {
    $native = json_encode($value, 0, $depth);
    $nativeError = json_last_error();
    $fast = fastjson_encode($value, 0, $depth);
    $fastError = fastjson_last_error();
    printf("%s: %s\n", $label,
        $fast === $native && $fastError === $nativeError ? 'same' : "DIFF native $nativeError fast $fastError");
}

/* fastjson_file_encode() and the fastjson_pointer_set() value share the path. */
$file = tempnam(sys_get_temp_dir(), 'fj');
var_dump(fastjson_file_encode($file, [["\xFF"]], 0, 1), fastjson_last_error());
unlink($file);
var_dump(fastjson_pointer_set('{"a":1}', '/a', [["\xFF"]], 2), fastjson_last_error());

/* Unchanged: partial output still truncates the over-deep subtree, and a
 * JsonSerializable object inside it ends the check without calling it. */
var_dump(fastjson_encode([["\xFF"]], JSON_PARTIAL_OUTPUT_ON_ERROR, 1), fastjson_last_error());
var_dump(fastjson_encode([[new Wraps("\xFF")]], 0, 1), fastjson_last_error());

fclose($resource);
?>
--EXPECT--
list utf8: 5 same
object utf8: 5 same
utf8 after scalars: 5 same
nested container first: 1 same
utf8 before container: 5 same
empty array: 1 same
nan only: 1 same
nan then utf8: 5 same
resource: 8 same
non-backed enum: 11 same
recursion: 6 same
stdClass: 5 same
declared props: 5 same
materialized props: 5 same
private prop skipped: 1 same
unset typed prop: 1 same
jsonSerialize $this: 5 same
force object: 5 same
numeric check: 5 same
utf8 ignore: 1 same
serializable enum: 1 same
serializable object: 1 same
INF before deep utf8: 5 same
INF before deep object: 5 same
malformed key: same
malformed key then utf8: same
malformed key then nan: same
malformed key then deep: same
malformed key, valid key: same
malformed key deeper: same
malformed key at depth 2: same
malformed key, resource: same
bool(false)
int(5)
bool(false)
int(5)
string(6) "[null]"
int(1)
bool(false)
int(1)
