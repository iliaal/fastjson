--TEST--
fastjson frameless calls release their arguments when a later argument is rejected
--EXTENSIONS--
fastjson
--FILE--
<?php
final class Thrower {
    public function __toString(): string { throw new RuntimeException('no'); }
}
$json = str_repeat(' ', 10) . '{"a":1}';
$ptr = str_repeat('/', 1) . 'a';

function report(Throwable $e): void { echo get_class($e), "\n"; }

try { fastjson_pointer_get($json, new Thrower); } catch (Throwable $e) { report($e); }
try { fastjson_pointer_get($json, $ptr, []); } catch (Throwable $e) { report($e); }
try { fastjson_pointer_exists($json, []); } catch (Throwable $e) { report($e); }
try { fastjson_pointer_exists($json, $ptr, []); } catch (Throwable $e) { report($e); }
try { fastjson_merge_patch($json, new Thrower); } catch (Throwable $e) { report($e); }
try { fastjson_merge_patch($json, $json, []); } catch (Throwable $e) { report($e); }
try { fastjson_validate($json, []); } catch (Throwable $e) { report($e); }
try { fastjson_validate($json, 512, []); } catch (Throwable $e) { report($e); }
try { fastjson_decode($json, []); } catch (Throwable $e) { report($e); }
set_error_handler(function (int $no, string $msg): bool { throw new ErrorException($msg); });
try { fastjson_validate($json, 12.5); } catch (Throwable $e) { report($e); }
var_dump($json === str_repeat(' ', 10) . '{"a":1}', $ptr);
?>
--EXPECT--
RuntimeException
TypeError
TypeError
TypeError
RuntimeException
TypeError
TypeError
TypeError
TypeError
ErrorException
bool(true)
string(2) "/a"
