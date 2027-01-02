--TEST--
Trimming fastjson_encode() and fastjson_pointer_set() output does not raise peak memory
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
/* A result in a block over 2 MiB that needs less than 2 MiB can only move into
 * a run of pages, copied while the old block is still held, and that run can
 * take a new 2 MiB chunk. Each child sets a memory_limit that the untrimmed
 * output fits under with about 1 MiB to spare, and a trim that takes a new
 * chunk goes past it. The child runs with a fixed environment
 * (child_env.inc), since PHP copies the environment into $_SERVER and $_ENV
 * and so into the heap being measured. */
function run_child(string $what, string $setup, string $call, int $extra): void
{
    $module = null;
    foreach (file('/proc/self/maps', FILE_IGNORE_NEW_LINES) as $mapping) {
        if (preg_match('~\s(/\S+/fastjson\.so)$~', $mapping, $match)) {
            $module = $match[1];
            break;
        }
    }
    $code = $setup
        . 'ini_set("memory_limit", (string) (memory_get_usage(true) + ' . $extra . '));'
        . '$r = ' . $call . ';'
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

/* Replacing 3,000,000 bytes with 1,000,000 parses the document and starts
 * from a buffer of its size. Untrimmed, the edit peaks about 13.4 MiB over
 * the inputs. */
run_child('shrink edit',
    '$doc = "{\"k\":\"" . str_repeat("a", 3000000) . "\",\"n\":1}"; $v = str_repeat("b", 1000000);',
    'fastjson_pointer_set($doc, "/k", $v)', 29 << 19);
echo strlen('{"k":"' . str_repeat('b', 1000000) . '","n":1}'), ' ',
    md5('{"k":"' . str_repeat('b', 1000000) . '","n":1}'), "\n";

/* 343,000 accented letters encode to 2,058,002 bytes, which escape reservations
 * leave in a block over 2 MiB. Untrimmed, that block is about 2.1 MiB. */
run_child('escaped encode',
    '$v = str_repeat("\u{e9}", 343000);',
    'fastjson_encode($v)', 3 << 20);
$v = str_repeat("\u{e9}", 343000);
echo strlen(json_encode($v)), ' ', md5(json_encode($v)), "\n";
?>
--EXPECT--
shrink edit: 1000014 e1f8a77767e48dd5885c676080252eb2
1000014 e1f8a77767e48dd5885c676080252eb2
escaped encode: 2058002 f8a05e5ef504c8e7736a30ef654f1767
2058002 f8a05e5ef504c8e7736a30ef654f1767
