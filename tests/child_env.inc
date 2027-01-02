<?php
/* The environment a test's child PHP process starts with. PHP copies every
 * environment variable into $_SERVER and $_ENV before the child's code runs,
 * so a large environment changes the heap layout that memory_limit tests
 * measure. Children get only the variables passed in $set and the ones that
 * pick the temporary folder, library paths and sanitizer options. */
function fastjson_child_env(array $set = []): array
{
    $env = [];
    foreach (['TMPDIR', 'TEMP', 'TMP', 'SystemRoot', 'LD_LIBRARY_PATH', 'LD_PRELOAD',
              'ASAN_OPTIONS', 'UBSAN_OPTIONS', 'LSAN_OPTIONS', 'MSAN_OPTIONS'] as $name) {
        $value = getenv($name);
        if ($value !== false) {
            $env[$name] = $value;
        }
    }
    return $set + $env;
}
