--TEST--
fastjson_file_decode preserves low-memory regular-file reads with write-only filters
--EXTENSIONS--
fastjson
--INI--
memory_limit=128M
--FILE--
<?php
$file = tempnam(sys_get_temp_dir(), 'fjwrite');
try {
    // Dense enough for the buffered reader plus yyjson's copy to exceed the
    // limit, but still fits when yyjson parses the original padded buffer.
    $size = 28245391;
    $value = substr(str_repeat('ready-for-dispatch-', 7), 0, 128);
    $row = '"' . $value . '",';
    $count = intdiv($size - 3, strlen($row));
    $stream = fopen($file, 'wb');
    fwrite($stream, '[');
    $batch = str_repeat($row, 8192);
    for ($i = 0; $i < intdiv($count, 8192); ++$i) {
        fwrite($stream, $batch);
    }
    fwrite($stream, str_repeat($row, $count % 8192) . '0]');
    fwrite($stream, str_repeat(' ', $size - ($count * strlen($row) + 3)));
    fclose($stream);
    unset($batch);
    // A write-side transformation must neither affect the bytes read nor
    // force the file through the memory-heavier buffered path.
    $result = fastjson_file_decode('php://filter/write=string.toupper/resource=' . $file, true);
    if (count($result) !== $count + 1 || $result[$count] !== 0 || fastjson_last_error() !== JSON_ERROR_NONE) {
        echo "FAIL shape/error\n";
    } else {
        $matches = true;
        for ($i = 0; $i < $count; ++$i) {
            if ($result[$i] !== $value) {
                $matches = false;
                break;
            }
        }
        echo $matches ? "OK\n" : "FAIL value\n";
    }
} finally {
    unlink($file);
}
?>
--EXPECT--
OK
