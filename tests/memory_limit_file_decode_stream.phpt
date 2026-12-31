--TEST--
fastjson_file_decode stops buffered reads at memory_limit, preserving the error contract
--EXTENSIONS--
fastjson
--SKIPIF--
<?php require __DIR__ . '/memory_limit_skipif.inc'; ?>
--FILE--
<?php

require __DIR__ . '/memory_limit_child.inc';

$filtered = tempnam(sys_get_temp_dir(), 'fjfilter');
$malformed = tempnam(sys_get_temp_dir(), 'fjretry');
try {
    $file = fopen($filtered, 'wb');
    fwrite($file, '"');
    $chunk = str_repeat('a', 1 << 20);
    for ($i = 0; $i < 16; ++$i) {
        fwrite($file, $chunk);
    }
    fwrite($file, '"');
    fclose($file);
    unset($chunk);
    $file = fopen($malformed, 'wb');
    fwrite($file, '!');
    ftruncate($file, 3500000);
    fclose($file);

    $prefix = 'fastjson_encode(INF); register_shutdown_function(static function () {
        echo "shutdown error=", fastjson_last_error(), "\n";
    }); ';
    $filterPath = var_export('php://filter/read=string.toupper/resource=' . $filtered, true);
    $retryPath = var_export($malformed, true);
    // Both filtered stream fallback and regular-file parse-error reread use
    // the buffered reader. The latter first parses INSITU and rewinds.
    foreach ([[$filterPath, 4], [$retryPath, 6]] as [$path, $limit]) {
        memory_limit_child($prefix . "fastjson_file_decode($path);", $limit, 'shutdown error=0');
        memory_limit_child($prefix . "fastjson_file_decode($path, null, 512, JSON_THROW_ON_ERROR);",
            $limit, 'shutdown error=' . JSON_ERROR_INF_OR_NAN);
    }
    // Write filters can also re-enter during an INSITU retry's rewind or
    // final flush, or during direct close after a successful INSITU parse.
    $body = <<<'PHP'
class ClosingOomFilter extends php_user_filter {
    public function filter($in, $out, &$consumed, $closing): int {
        if (($closing ? 'flush' : 'rewind') === $GLOBALS['phase']) {
            fastjson_encode(INF);
            $GLOBALS['big'] = str_repeat('x', 5 << 20);
        }
        return PSFS_PASS_ON;
    }
}
stream_filter_register('fjcloseoom', ClosingOomFilter::class);
PHP;
    foreach (['null', '!', '[1e309]'] as $payload) {
        file_put_contents($malformed, $payload);
        $path = var_export('php://filter/write=fjcloseoom/resource=' . $malformed, true);
        foreach ($payload === 'null' ? ['flush'] : ['rewind', 'flush'] as $phase) {
            $callback = $prefix . $body . '$phase = ' . var_export($phase, true) . ';';
            memory_limit_child($callback . "fastjson_file_decode($path);", 4, 'shutdown error=0');
            memory_limit_child($callback . "fastjson_file_decode($path, null, 512, JSON_THROW_ON_ERROR);",
                4, 'shutdown error=' . JSON_ERROR_INF_OR_NAN);
        }
    }
} finally {
    unlink($filtered);
    unlink($malformed);
}
?>
--EXPECT--
OK
OK
OK
OK
OK
OK
OK
OK
OK
OK
OK
OK
OK
OK
