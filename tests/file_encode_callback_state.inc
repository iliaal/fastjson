<?php
/* Child of file_encode_callback_state.phpt: a fatal callback cannot be tested
 * by catching an exception in the parent. */
final class EncodeCallbackState {
    public $context;
    public static string $phase;
    public static string $action;
    public static array $expected;
    public static int $hits = 0;
    public static ?bool $cleanupState = null;
    public static string $written = '';

    public static function hit(string $phase): void {
        if ($phase !== self::$phase || self::$hits++ !== 0) {
            return;
        }
        fastjson_decode('[!');
        if (self::$action === 'fatal') {
            trigger_error('callback stop', E_USER_ERROR);
        }
    }
    public function stream_open($path, $mode, $options, &$openedPath): bool {
        self::hit('open');
        return true;
    }
    public function stream_write(string $data): int {
        self::hit('write');
        self::$written .= $data;
        return strlen($data);
    }
    public function stream_flush(): bool {
        self::hit('flush');
        return true;
    }
    public static function cleanupRequired(): bool {
        return self::$action === 'fatal' && in_array(self::$phase, ['write', 'flush', 'filter-write'], true);
    }
    public function stream_close(): void {
        if (self::cleanupRequired()) {
            self::$cleanupState = fastjson_last_error_info() === self::$expected;
        }
        self::hit('close');
    }
}
final class EncodeCallbackFilter extends php_user_filter {
    public function onCreate(): bool {
        EncodeCallbackState::hit('filter-create');
        return true;
    }
    public function onClose(): void {
        EncodeCallbackState::hit('filter-destroy');
    }
    public function filter($in, $out, &$consumed, $closing): int {
        EncodeCallbackState::hit($closing ? 'filter-close' : 'filter-write');
        while ($bucket = stream_bucket_make_writeable($in)) {
            $consumed += $bucket->datalen;
            stream_bucket_append($out, $bucket);
        }
        return PSFS_PASS_ON;
    }
}

stream_wrapper_register('fjencstate', EncodeCallbackState::class);
stream_filter_register('fjencstate', EncodeCallbackFilter::class);
EncodeCallbackState::$phase = $argv[1];
EncodeCallbackState::$action = $argv[2];
$flags = (int)$argv[3];
$value = $flags & JSON_PARTIAL_OUTPUT_ON_ERROR ? [INF] : ['ok' => true];
$encoded = fastjson_encode($value, $flags);
$encodeState = fastjson_last_error_info();
fastjson_decode("[\n!");
$prior = fastjson_last_error_info();
$throw = ($flags & JSON_THROW_ON_ERROR) && !($flags & JSON_PARTIAL_OUTPUT_ON_ERROR);
EncodeCallbackState::$expected = $throw ? $prior : $encodeState;

register_shutdown_function(static function (): void {
    // A missing close must not look like a successful cleanup-state check.
    $cleanup = !EncodeCallbackState::cleanupRequired() ? 'NA'
        : (EncodeCallbackState::$cleanupState === null ? 'MISSING'
            : (EncodeCallbackState::$cleanupState ? 'OK' : 'BAD'));
    echo 'state=', fastjson_last_error_info() === EncodeCallbackState::$expected ? 'OK' : 'BAD',
         '; cleanup=', $cleanup,
         '; hit=', EncodeCallbackState::$hits > 0 ? 'yes' : 'no', "\n";
});
$path = str_starts_with($argv[1], 'filter-')
    ? 'php://filter/write=fjencstate/resource=fjencstate://sink'
    : 'fjencstate://sink';
$result = fastjson_file_encode($path, $value, $flags);
echo $result && EncodeCallbackState::$written === $encoded ? "returned OK\n" : "returned BAD\n";
