--TEST--
FastJSON preserves escaping at eight-byte ASCII copy boundaries
--EXTENSIONS--
fastjson
--FILE--
<?php
$path = tempnam(sys_get_temp_dir(), 'fastjson');
$count = 0;
try {
    foreach ([0, JSON_UNESCAPED_SLASHES | JSON_UNESCAPED_UNICODE, JSON_HEX_TAG] as $flags) {
        foreach ([7, 8, 15, 16, 23, 24, 31, 32] as $length) {
            foreach (['X', '/', '"', "\\", "\t", 'é', '<'] as $character) {
                for ($offset = 0; $offset < $length; ++$offset) {
                    $value = substr_replace(str_repeat('A', $length), $character, $offset, 1);
                    $object = ['code' => $value, $value => 'ready'];
                    if (fastjson_encode($object, $flags) !== json_encode($object, $flags)) {
                        throw new RuntimeException("Encode mismatch at $length:$offset");
                    }
                    if (!fastjson_file_encode($path, $object, $flags)
                        || file_get_contents($path) !== json_encode($object, $flags)) {
                        throw new RuntimeException("File encode mismatch at $length:$offset");
                    }
                    if (fastjson_pointer_set('{"code":null}', '/code', $value, flags: $flags)
                        !== json_encode(['code' => $value], $flags)) {
                        throw new RuntimeException("Pointer replace mismatch at $length:$offset");
                    }
                    if (fastjson_pointer_set(json_encode($object, $flags), '/code', 'done', flags: $flags)
                        !== json_encode(['code' => 'done', $value => 'ready'], $flags)) {
                        throw new RuntimeException("Pointer copy mismatch at $length:$offset");
                    }
                    ++$count;
                }
            }
        }
    }
    // The large-string writer also shares the ASCII copy helper.
    foreach (['ABCDEFGH', 'ABC/EFGH', 'ABCéEFG'] as $tail) {
        $value = str_repeat('A', 8 * 1024 * 1024) . $tail;
        if (fastjson_encode($value) !== json_encode($value)) {
            throw new RuntimeException('Large string mismatch');
        }
        ++$count;
    }
} finally {
    unlink($path);
}
echo $count, " cases\n";
?>
--EXPECT--
3279 cases
