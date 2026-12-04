--TEST--
fastjson_file_decode: reading a directory is an I/O failure, not empty JSON
--EXTENSIONS--
fastjson
--SKIPIF--
<?php
if (PHP_OS_FAMILY === 'Windows') die('skip directories cannot be opened for reading on Windows');
if (@fopen(__DIR__, 'rb') === false) die('skip platform cannot open a directory for reading');
?>
--FILE--
<?php
var_dump(@fastjson_file_decode(__DIR__, true));
var_dump(fastjson_last_error() === JSON_ERROR_SYNTAX);
echo fastjson_last_error_msg(), "\n";

try {
    var_dump(@fastjson_file_decode(__DIR__, true, 512, JSON_THROW_ON_ERROR));
} catch (Throwable $e) {
    echo get_class($e), ': ', $e->getMessage(), "\n";
}
echo fastjson_last_error_msg(), "\n";
?>
--EXPECT--
NULL
bool(true)
Failed to read file
NULL
Failed to read file
