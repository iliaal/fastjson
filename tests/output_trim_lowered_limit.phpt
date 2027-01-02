--TEST--
Trimming fastjson_encode() and fastjson_file_encode() output stays under a memory_limit lowered after a higher peak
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
require __DIR__ . '/child_env.inc';
/* A string that fails with JSON_PARTIAL_OUTPUT_ON_ERROR leaves its 3 MiB
 * reservation in the buffer, and the 60,000-byte result would move into a run
 * of 15 pages. Each child first reaches a peak of 60 MiB, then fills its
 * chunks with 15-page blocks until one more needs a new chunk, so no run of 15
 * free pages is left. It gives back every cached chunk (a memory_limit below
 * the real size frees one per call and fails once none is left), sets
 * memory_limit to 1 MiB more than the untrimmed output needs, and encodes. A
 * move there takes a new 2 MiB chunk and goes past the limit. The child runs
 * with a fixed environment (child_env.inc), since PHP copies the environment
 * into $_SERVER and $_ENV and so into the heap being measured. */
function run_child(string $what, string $call): void
{
    $module = null;
    foreach (file('/proc/self/maps', FILE_IGNORE_NEW_LINES) as $mapping) {
        if (preg_match('~\s(/\S+/fastjson\.so)$~', $mapping, $match)) {
            $module = $match[1];
            break;
        }
    }
    $code = '$big = str_repeat("x", 60 << 20); unset($big);'
        . '$v = [str_repeat("\xff", 3 << 20), str_repeat("a", 60000)];'
        . '$fill = array_fill(0, 2000, null); $real = memory_get_usage(true); $i = 0;'
        . 'while (memory_get_usage(true) === $real) { $fill[$i++] = str_repeat("p", 15 * 4096 - 200); }'
        . '$fill[--$i] = null;'
        . 'while (@ini_set("memory_limit", (string) (memory_get_usage(true) - (2 << 20))) !== false) {}'
        . 'ini_set("memory_limit", (string) (memory_get_usage(true) + (4 << 20)));'
        . '$file = tempnam(sys_get_temp_dir(), "fj");'
        . '$r = ' . $call . ';'
        . 'if ($r === true) { $r = file_get_contents($file); } unlink($file);'
        . 'echo strlen($r), " ", md5($r), "\n";';
    $command = [
        PHP_BINARY, '-n', '-d', "extension={$module}", '-d', 'memory_limit=-1',
        '-r', $code,
    ];
    $process = proc_open($command, [1 => ['pipe', 'w'], 2 => ['pipe', 'w']], $pipes, null,
        fastjson_child_env(['USE_ZEND_ALLOC' => '1', 'USE_TRACKED_ALLOC' => '0']));
    $output = stream_get_contents($pipes[1]) . stream_get_contents($pipes[2]);
    fclose($pipes[1]);
    fclose($pipes[2]);
    $status = proc_close($process);
    echo $what, ': ', $status === 0 ? trim($output) : "exit $status " . substr(trim($output), -200), "\n";
}

run_child('encode', 'fastjson_encode($v, JSON_PARTIAL_OUTPUT_ON_ERROR)');
run_child('file encode', 'fastjson_file_encode($file, $v, JSON_PARTIAL_OUTPUT_ON_ERROR)');
$want = '[null,"' . str_repeat('a', 60000) . '"]';
echo strlen($want), ' ', md5($want), "\n";
?>
--EXPECT--
encode: 60009 ce4983268bdb6d3cd212537707027828
file encode: 60009 ce4983268bdb6d3cd212537707027828
60009 ce4983268bdb6d3cd212537707027828
