--TEST--
A completed encode with a pending memory-limit error cannot open a file or start a splice
--EXTENSIONS--
fastjson
--FILE--
<?php
$path = tempnam(sys_get_temp_dir(), 'fj-final-');
try {
    $value = array_fill(0, 11, -9223372036854775807);
    $encoded = fastjson_encode($value);
    if ($encoded !== json_encode($value)) throw new RuntimeException('ordinary encoding mismatch');
    if (!fastjson_file_encode($path, $value) || file_get_contents($path) !== $encoded) {
        throw new RuntimeException('ordinary file write mismatch');
    }
    if (fastjson_pointer_set('{"target":0}', '/target', $value) !== '{"target":'.$encoded.'}') {
        throw new RuntimeException('ordinary splice mismatch');
    }
    echo "ordinary outputs: ok\n";
} finally {
    unlink($path);
}

if (PHP_OS_FAMILY !== 'Linux' || PHP_INT_SIZE !== 8 || !is_readable('/proc/self/maps')
        || getenv('USE_ZEND_ALLOC') === '0' || !function_exists('proc_open')) {
    echo "tracked probe unavailable\n";
    exit;
}
$module = null;
foreach (file('/proc/self/maps') as $mapping) {
    if (preg_match('~\s(/[^\n]*?/fastjson\.so)\s*$~', $mapping, $m)) {
        $module = $m[1];
        break;
    }
}
if ($module === null) throw new RuntimeException('cannot locate extension');

function child(string $module, string $code, array $args = [], int $hard = 150): array {
    $env = getenv();
    $env['USE_ZEND_ALLOC'] = '0';
    $env['USE_TRACKED_ALLOC'] = '1';
    $process = proc_open(array_merge([PHP_BINARY, '-n', '-d', 'extension=' . $module,
        '-d', 'display_errors=1', '-d', 'log_errors=0', '-d', "memory_hard_limit_percent=$hard",
        '-r', $code, '--'], $args),
        [0 => ['pipe', 'r'], 1 => ['pipe', 'w'], 2 => ['redirect', 1]], $pipes, null, $env);
    if (!is_resource($process)) throw new RuntimeException('cannot start child');
    fclose($pipes[0]);
    $out = stream_get_contents($pipes[1]);
    fclose($pipes[1]);
    return [proc_close($process), $out];
}
[$status, $capability] = child($module,
    'echo ini_get("memory_hard_limit_percent") !== false && memory_get_usage(true) > 0 ? "yes" : "no";');
if ($status !== 0 || !in_array($capability, ['yes','no'], true)) {
    throw new RuntimeException("broken capability probe: $status $capability");
}
if ($capability === 'no') {
    echo "tracked probe unavailable\n";
    exit;
}

$fileCode = <<<'PHP'
[$script,$dest,$mode,$flags] = $argv;
$flags = (int)$flags;
$val = array_fill(0,11,-9223372036854775807);
fastjson_decode('{bad');
$old = fastjson_last_error_info();
stream_context_get_default(); // Only the encoder, not context creation, may hit the limit.
$before = 0;
register_shutdown_function(function()use($dest,$old,&$before){
    ini_set('memory_limit','64M');
    $retained = memory_get_usage(true)-$before;
    $exists = is_file($dest);
    $txt = $exists ? file_get_contents($dest) : '';
    echo "shutdown ", !$exists ? 'absent' : ($txt === 'OLD' ? 'old' : 'changed'),
        " error ", fastjson_last_error_info() === $old ? 'old' : (fastjson_last_error() === 0 ? 'clear' : 'wrong'),
        " retained ", $retained, "\n";
});
$before = memory_get_usage(true);
if (ini_set('memory_limit',(string)($before+2000)) === false) throw new RuntimeException('limit failed');
// 11 long scalars cross the writer's first growth boundary on the last
// element. A core allocation is a same-fatal accounting control.
if ($mode === 'file') fastjson_file_encode($dest,$val,$flags);
elseif ($mode === 'control') $dummy = str_repeat('z',3800);
else fastjson_encode($val,$flags);
echo "returned\n";
PHP;
function checkFatal(array $result, string $pattern, int $allocation): int {
    [$status, $out] = $result;
    if ($status !== 255 || !str_contains($out, 'Allowed memory size of')
            || !str_contains($out, "tried to allocate $allocation bytes")
            || str_contains($out, 'Hard memory limit') || str_contains($out, "returned\n")
            || !preg_match($pattern, $out, $m)) {
        throw new RuntimeException("unexpected child ($status): $out");
    }
    return (int)$m[1];
}
$dest = tempnam(sys_get_temp_dir(), 'fj-oom-');
try {
    foreach (['old', 'absent'] as $state) {
        foreach ([0, JSON_THROW_ON_ERROR] as $flags) {
            if ($state === 'old') file_put_contents($dest, 'OLD');
            elseif (is_file($dest)) unlink($dest);
            $expectedError = $flags ? 'old' : 'clear';
            // The control preserves the seeded state (no encoding call).
            $control = checkFatal(child($module,$fileCode,[$dest,'control',(string)$flags]),
                "/shutdown $state error old retained (-?\d+)/", 3832);
            foreach (['file','encode'] as $mode) {
                $actual = checkFatal(child($module,$fileCode,[$dest,$mode,(string)$flags]),
                    "/shutdown $state error $expectedError retained (-?\d+)/",3840);
                if (abs($actual-$control) >= 256) throw new RuntimeException('encoded buffer retained');
            }
            echo "$state/$expectedError: no output or retained allocation\n";
        }
    }
} finally {
    if (is_file($dest)) unlink($dest);
}

$pointerCode = <<<'PHP'
[$script,$n,$flags] = $argv;
$doc = '{"payload":"'.str_repeat('x',262144).'","target":0}';
$flags = (int)$flags;
fastjson_decode('{bad');
$old = fastjson_last_error_info();
$before=0;
register_shutdown_function(function()use($old,&$before) {
    ini_set('memory_limit','64M');
    echo "shutdown ", fastjson_last_error_info() === $old ? 'old' : (fastjson_last_error()===0?'clear':'wrong'),
        " retained ", memory_get_usage(true)-$before,"\n";
});
class Replacement implements JsonSerializable {
    public function __construct(public int $n) {}
    public function jsonSerialize(): mixed {
        $val = array_fill(0,$this->n,-9223372036854775807);
        echo "ready\n";
        if (ini_set('memory_limit',(string)(memory_get_usage(true)+2000)) === false) {
            throw new RuntimeException('limit failed');
        }
        return $val;
    }
}
$before=memory_get_usage(true);
fastjson_pointer_set($doc,'/target',new Replacement((int)$n),512,$flags);
echo "returned\n";
PHP;
foreach ([0, JSON_THROW_ON_ERROR] as $flags) {
    $error = $flags ? 'old' : 'clear';
    // 12 items hit the same growth but the next iteration already stops
    // at the existing pending-OOM check. Use that as the cleanup control.
    $result = child($module,$pointerCode,['12',(string)$flags],110);
    $control = checkFatal($result,"/shutdown $error retained (-?\d+)/",3840);
    $result = child($module,$pointerCode,['11',(string)$flags],110);
    if (!str_contains($result[1],"ready\n")) throw new RuntimeException('callback not reached');
    $actual = checkFatal($result,"/shutdown $error retained (-?\d+)/",3840);
    if (abs($actual-$control) >= 256) throw new RuntimeException('replacement buffer retained');
    echo "pointer/$error: shutdown and accounting intact\n";
}
?>
--EXPECTREGEX--
ordinary outputs: ok\n(?:tracked probe unavailable|old\/clear: no output or retained allocation\nold\/old: no output or retained allocation\nabsent\/clear: no output or retained allocation\nabsent\/old: no output or retained allocation\npointer\/clear: shutdown and accounting intact\npointer\/old: shutdown and accounting intact)
