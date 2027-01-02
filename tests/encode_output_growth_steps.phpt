--TEST--
Output over 2 MiB grows in steps, and by pages where a copy may follow or memory_limit is close
--EXTENSIONS--
fastjson
--SKIPIF--
<?php
if (!is_readable('/proc/self/maps')) {
    die('skip needs /proc/self/maps to find the module');
}
?>
--FILE--
<?php
/* The value is a list of pairs: a Probe, which encodes to one digit, and $item.
 * The probe counts how often memory_get_usage() has changed since pair $from:
 * once per growth of the output buffer. Children run with the Zend allocator
 * and keep only the environment that a sanitizer build needs. */
const PROBE = <<<'PHP'
final class Probe implements JsonSerializable
{
    public static int $from = 0, $n = 0, $last = 0, $grown = -1;
    public static array $pages;
    public function jsonSerialize(): mixed
    {
        if (++self::$n >= self::$from && memory_get_usage() !== self::$last) {
            self::$pages[++self::$grown & 3] = (memory_get_usage() - self::$last) >> 12;
            self::$last = memory_get_usage();
        }
        return 1;
    }
}
PHP;

function run_php(string $code): array
{
    static $module = null;
    foreach ($module === null ? file('/proc/self/maps', FILE_IGNORE_NEW_LINES) : [] as $mapping) {
        if (preg_match('~\s(/\S+/fastjson\.so)$~', $mapping, $match)) {
            $module = $match[1];
            break;
        }
    }
    $env = ['USE_ZEND_ALLOC' => '1', 'USE_TRACKED_ALLOC' => '0'];
    foreach (['LD_PRELOAD', 'LD_LIBRARY_PATH', 'ASAN_OPTIONS', 'UBSAN_OPTIONS', 'LSAN_OPTIONS'] as $name) {
        if (getenv($name) !== false) {
            $env[$name] = getenv($name);
        }
    }
    $process = proc_open(
        [PHP_BINARY, '-n', '-d', "extension=$module", '-d', 'memory_limit=-1', '-r', $code],
        [1 => ['pipe', 'w'], 2 => ['pipe', 'w']], $pipes, null, $env);
    $output = stream_get_contents($pipes[1]) . stream_get_contents($pipes[2]);
    return [proc_close($process), $output];
}

function run_child(string $what, string $item, int $from, int $to, int $room = 0,
                   int $flags = 0, bool $set = false): void
{
    $call = $set ? 'fastjson_pointer_set(\'{"k":1}\', "/k", $v)' : "fastjson_encode(\$v, $flags)";
    $want = $set ? '\'{"k":\' . json_encode($v) . \'}\'' : "json_encode(\$v, $flags)";
    /* $from and $to are output sizes. */
    $code = PROBE . "
        Probe::\$pages = array_fill(0, 4, 0);
        \$pair = [new Probe, $item];
        \$size = strlen(json_encode([\$pair], $flags)) - 1;
        \$v = array_fill(0, intdiv($to, \$size), \$pair);
        Probe::\$n = Probe::\$last = 0; Probe::\$grown = -1; Probe::\$from = intdiv($from, \$size) + 1; \$s = '';
        if ($room) { ini_set('memory_limit', (string) (memory_get_usage(true) + $room)); }
        \$s = $call;
        \$grown = Probe::\$grown . ' ' . implode(',', array_slice(Probe::\$pages, 1, Probe::\$grown));
        ini_set('memory_limit', '-1');
        echo \$grown, ' ', \$s === $want ? 'same' : 'different';";
    [$status, $output] = run_php($code);
    if ($status !== 0 || !preg_match('~^(\d+) ([\d,]+) same$~', $output, $match)) {
        echo "$what: exit $status ", substr($output, -300), "\n";
        return;
    }
    $grown = (int) $match[1];
    if ($to - $from < 20000) {
        echo "$what: $match[2] pages\n";
        return;
    }
    echo "$what: ", getenv('SHOW') ? $grown : ($grown > 90 ? 'many' : ($grown < 25 ? 'few' : $grown)), "\n";
}

const MB = 1 << 20;
const TEXT = 'str_repeat("abcdefgh", 5)';
/* A MiB is 256 pages. */
run_child('below 2 MiB', TEXT, MB, 2 * MB - 50000);
run_child('strings', TEXT, 2 * MB + 50000, 4 * MB);
run_child('accented strings', 'str_repeat("\u{e9}t\u{e9}", 10)', 2 * MB + 50000, 4 * MB);
run_child('long strings', 'str_repeat("abcdefgh", 1500)', 2 * MB + 50000, 4 * MB);
run_child('integers', 'range(1000, 1099)', 2 * MB + 50000, 4 * MB);
run_child('integer keys', 'array_fill(1000, 50, 7)', 2 * MB + 50000, 4 * MB);
run_child('fractions', 'array_fill(0, 50, 1234.5678)', 2 * MB + 50000, 4 * MB);
run_child('whole floats', 'array_fill(0, 50, 1234.0)', 2 * MB + 50000, 4 * MB, 0,
    JSON_PRESERVE_ZERO_FRACTION);
/* Blocks of literals need the engine's stack limit check (PHP 8.3+). */
if (ini_get('zend.max_allowed_stack_size') !== false) {
    run_child('booleans', 'array_fill(0, 640, true)', 2 * MB + 50000, 4 * MB);
} else {
    echo "booleans: few\n";
}
run_child('pretty', TEXT, 2 * MB + 50000, 4 * MB, 0,
    JSON_PRETTY_PRINT);
run_child('pretty and deep', str_repeat('[', 14) . '...array_fill(0, 100, "")' . str_repeat(']', 14), 2 * MB + 50000, 4 * MB, 0,
    JSON_PRETTY_PRINT);
run_child('pointer set', TEXT, 2 * MB + 50000, 4 * MB, 0, 0, true);

/* An edit writes the rest of the document without calling back, so compare the
 * peaks of two edits of equally long documents. Every slash adds a byte to the
 * output, which ends 5 and 25 pages past 4 MiB: in the same step. */
$peaks = [];
foreach ([5, 25] as $pages) {
    [, $peaks[]] = run_php('$unit = "\"" . str_repeat("a", 37) . "\","; $n = 100000;
        $extra = (4 << 20) + ' . $pages . ' * 4096 - 2000 - 40 * $n;
        $slash = "\"" . str_repeat("/", 5) . str_repeat("a", 32) . "\",";
        $doc = "{\"n\":1,\"k\":[" . str_repeat($slash, intdiv($extra, 5));
        $doc .= str_repeat($unit, $n - intdiv($extra, 5)) . "0]}";
        $s = fastjson_pointer_set($doc, "/n", 2);
        echo memory_get_peak_usage() >> 12;');
}
echo 'rest of an edit: ', $peaks[1] - $peaks[0], " pages\n";

/* The growth that crosses a 2 MiB boundary may have to copy, so it stays at one
 * page, and the next one is a step. */
run_child('crossing 2 MiB', TEXT, 2 * MB - 5000, 2 * MB + 9000);
run_child('crossing 4 MiB', TEXT, 4 * MB - 1000, 4 * MB + 9000);

/* The output moves to a new block as it passes 2 MiB, and may move again. This
 * limit has room for that, but soon not for a second copy and a step more. */
run_child('limit close', TEXT, 2 * MB + 50000, 3 * MB, 7 * MB);
?>
--EXPECT--
below 2 MiB: many
strings: few
accented strings: few
long strings: few
integers: few
integer keys: few
fractions: few
whole floats: few
booleans: few
pretty: few
pretty and deep: few
pointer set: few
rest of an edit: 0 pages
crossing 2 MiB: 1,1,33 pages
crossing 4 MiB: 1,33 pages
limit close: many
