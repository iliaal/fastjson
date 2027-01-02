# Changelog

All notable changes to fastjson are documented here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and this project
adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Performance

- With neither UTF-8 repair flag set, flat arrays of at least 16 decoded values can share repeated 4–128 byte strings across nulls. When either of the first two cells is a string, the existing grouped/alternating sampler examines up to eight cells, skipping nulls and stopping at another type; equal-width samples must start with two equal strings or four alternating strings. The sampler retains adjacent sharing for strings of other widths, including long repeated runs following a short nullable prefix. This applies to `fastjson_decode()`, `fastjson_file_decode()`, `fastjson_pointer_get()`, and `fastjson_merge_patch()`. Decoding 8,192 generated shipment status cells with every other value null used 774,672–774,736 instead of 1,036,752 bytes of incremental peak PHP memory (25.3% less, PHP 8.4.28, AMD EPYC 9V74 Linux x86-64). Unique, three-value cycle, short-string, numeric and already-optimized non-null controls used unchanged heap. Decoded values are unchanged.
- Compact packed PHP arrays on PHP 8.3+ builds with Zend's native stack-limit
  checks reserve and write complete 64-cell prefixes of direct null/Boolean
  values at once in `fastjson_encode()`, `fastjson_file_encode()`, and
  `fastjson_pointer_set()` replacement encoding. References, holes, other
  values, short tails, and pretty/object output keep the existing path.
  Encoding 65,536 generated availability flags used 21.9% less CPU (25.0%
  with occasional nulls), and a record wrapping flags with every fifth entry null used 21.9% less
  (median paired reductions across seven alternating process pairs, PHP
  8.4.28, AMD EPYC 9V74 Linux x86-64). Integer and mixed-string controls
  showed no reliable gain; output and error handling are unchanged.

- Flat decoded arrays with at least 16 elements use the direct packed-fill loop when each of their first four values is null, Boolean, or numeric (including mixtures), in `fastjson_decode()`, `fastjson_file_decode()`, `fastjson_pointer_get()`, and `fastjson_merge_patch()`. Decoding 65,536 generated availability flags with occasional nulls took 0.782 ms instead of 1.037 ms of CPU time (24.6% less), and nullable integer offsets took 1.453 ms instead of 1.722 ms (15.6% less), on PHP 8.4.28, AMD EPYC 9V74 Linux x86-64 (median of five process medians). Previously optimized numeric-only and string-only controls showed no consistent gain. Decoded values and trailing repeated-string sharing are preserved.
- `fastjson_decode()`, `fastjson_file_decode()`, `fastjson_pointer_get()`, and `fastjson_merge_patch()` reuse equal 4–128-byte string values from a preceding sibling when the input is eligible for the existing key cache (at least 4 KiB) and neither UTF-8 repair flag is set. Decoding 8,192 generated shipment records with recurring warehouse, service, status and carrier labels used 11,067,392 instead of 12,853,064 bytes of incremental peak PHP memory as arrays, and 11,517,952 instead of 13,303,624 as objects (PHP 8.4.28, AMD EPYC 9V74 Linux x86-64). Unique-label controls used unchanged memory; timing was noisy, with the unique-object control showing a higher median CPU time (13% in one series). Decoded values are unchanged.

- `fastjson_encode()`, `fastjson_file_encode()`, and `fastjson_pointer_set()` apply `JSON_HEX_*` escapes while writing a string that needs them, instead of rewriting it afterwards. With all four flags, encoding 1,000 four-field rows with an apostrophe and HTML took 182 µs instead of 449 µs, 1,000 short links 67 µs instead of 321 µs, and a 1 MiB HTML string 1.43 ms instead of 7.46 ms, with a 7% higher memory peak for that string (fastest of 5 process medians, PHP 8.3.6, Linux x86-64, Intel Xeon @ 2.10GHz). Output is unchanged.
- With `JSON_HEX_*` flags, `fastjson_encode()`, `fastjson_file_encode()`, and `fastjson_pointer_set()` check a string under 8 KiB for bytes to escape while copying it, instead of scanning it first. With all four flags, encoding 1,000 five-field rows without such bytes took 86.3 µs instead of 146.6 µs, a list of 1,000 SKUs 8.2 µs instead of 18.0 µs, and setting one member of a document with those rows 164 µs instead of 222 µs (fastest of 5 process medians, PHP 8.3.6, Linux x86-64, Intel Xeon @ 2.10GHz). Output is unchanged.
- On SSE2 builds, `fastjson_encode()`, `fastjson_file_encode()`, and `fastjson_pointer_set()` write a string's escapes, such as `\/`, `\"`, and `\n`, from 16-byte blocks up to its first non-ASCII character. This covers strings under 8 MiB that no `JSON_HEX_*` flag changes. With no flags, encoding 1,000 GitHub API URLs took 33.8 µs instead of 54.1 µs, 1,000 strings that hold JSON 34.8 µs instead of 69.0 µs, and a 62,000-byte text with quotes and newlines 15.6 µs instead of 31.1 µs; 100 strings of nothing but escapes took 20.3 µs instead of 19.6 µs (median of 5 processes of 301 runs, PHP 8.3.6, Linux x86-64, Intel Xeon @ 2.10GHz). Output is unchanged.
- With `JSON_PRETTY_PRINT`, `fastjson_encode()` and `fastjson_file_encode()` write a line's leading comma, line break, indentation, and closing bracket in one step, down to 11 levels of indentation. `fastjson_encode()` took 57.6 µs instead of 68.7 µs for 1,000 five-field rows, 46.4 µs instead of 62.5 µs for 1,000 records with a description and two tags, and 15.8 µs instead of 21.7 µs for 5,000 integers (fastest of 24 processes, PHP 8.3.6, Linux x86-64, Intel Xeon @ 2.10GHz). Output is unchanged.
- `fastjson_encode()` and `fastjson_pointer_set()` give back the whole 4 KiB pages of the output buffer that a result doesn't reach, which a reservation for escapes or the size of an edited document can leave behind. A 115,002-byte string of non-ASCII text encoded to 118,784 bytes of memory instead of 131,072, a 100,002-byte string with quotes and line breaks to 102,400 instead of 114,688 (143,360 instead of 155,648 with `JSON_HEX_*` flags), and removing the rows from a 72,930-byte document left a 29-byte result in 4,096 bytes instead of 73,728 (PHP 8.3.6 and 8.7.0-dev, Linux x86-64, `memory_get_usage()`). Results under one page and results that fill their pages hold the same as before. A result under 2 MiB moves out of a buffer over 2 MiB only when it is 128 KiB or smaller, the copy fits under the peak already reached, and a new 2 MiB chunk fits under the current `memory_limit`; otherwise the buffer is cut in place to 2 MiB. Sizes count the allocator's block header (`ZEND_MM_OVERHEAD`), so debug builds give back the same pages. Replacing a 3,000,000-byte member with 1,000,000 bytes holds 2,097,208 bytes instead of 3,002,424, and replacing it with `1` holds 4,128, both with the same peak as before (19,107,840 bytes with `memory_get_peak_usage(true)`). In a fresh process peak memory is never higher than before; in one long process, 32 of 657 sizes and edits briefly reach one 2 MiB chunk more real memory and 42 reach less, depending on where earlier results sit. A 60 KB result moved out of a 3 MiB buffer takes 11.6 µs instead of 11.0 µs; other timings are unchanged within noise (minimum of 11 to 15 interleaved processes, PHP 8.3.6, Intel Xeon @ 2.10GHz). Output is unchanged.
- Output over 2 MiB from `fastjson_encode()`, `fastjson_file_encode()`, and `fastjson_pointer_set()` grows by up to 132 KiB at a time instead of page by page, which took a system call for each 4 KiB. `fastjson_encode()` took 13.0 ms instead of 14.8 ms for 100,000 six-field rows (10.4 MB), 18.4 ms instead of 22.7 ms for the same rows with `JSON_PRETTY_PRINT` (20.9 MB), and 7.7 ms instead of 10.4 ms for 400,000 short strings (11.5 MB) (median of 9 process medians, PHP 8.3.6, Linux x86-64, Intel Xeon @ 2.30GHz). Peak memory during a call can be up to 128 KiB higher. Output is unchanged. Output under 2 MiB, Windows builds, and calls whose `memory_limit` has no room for a second copy of the output grow as before.

### Fixed

- On PHP versions with deferred memory-limit errors (8.2.35+, 8.3.36+, 8.4.27+, 8.5.12+, and 8.6+), UTF-8 repair and shared escaped-string writers stop when allocation fails instead of growing to the hard memory limit. This covers encoding string values and member names, file encoding, decoded and merge-patch member names, and JSON Pointer replacements and repaired-key lookup. Shutdown handlers still run on these memory-limit failures; pointer-set throw mode preserves the entry error state after a replacement callback. Successful output is unchanged.
- On PHP builds with deferred memory-limit errors, a completed encode is discarded if its final allocation queues an error. `fastjson_file_encode()` does not open the destination in that case, and `fastjson_pointer_set()` does not allocate the spliced document. The engine reports the memory-limit error and shutdown handlers still run.
- `fastjson_file_encode()` restores the outer error code, message and source location when a user stream wrapper or write filter fatally bails out during open, write, flush or close. Throw mode preserves the entry state; non-throw and partial-output modes retain the encode result state. The encoded buffer is released before re-raising the bailout, and cleanup after a write or flush bailout sees the outer state. Normal I/O results and exceptions keep their existing contract.
- `fastjson_file_decode()` also preserves the outer error state and callback exception when a read-only regular file has a write-side stream filter. Regular files without read filters retain the low-memory INSITU reader, including write-only filters. Rewind and close callbacks are guarded, including parse retries, callback bailouts and attempts to close the stream during a rewind; memory-limit errors raised during close prevent further decoding.
- `fastjson_file_decode()` restores the outer error state after reentrant stream wrapper and filter callbacks, including a deferred memory-limit error or a callback bailout. The prior error and source location remain intact under `JSON_THROW_ON_ERROR`; non-throw operations retain their own error state. Normal I/O and parse errors retain their existing contract.
- On PHP versions with deferred memory-limit errors (8.2.35+, 8.3.36+, 8.4.27+, 8.5.12+, and 8.6+), `fastjson_file_decode()` stops buffered reads and buffer growth once memory_limit is reached, including filtered streams and regular-file parse-error rereads. Large filtered inputs no longer reach the hard memory limit and skip shutdown handlers; the memory-limit fatal error does not overwrite the decode error state with a file-read syntax error. Earlier PHP releases continue to bail out at memory_limit.
- On PHP 8.4+, `fastjson_encode()`, `fastjson_file_encode()`, and `fastjson_pointer_set()` refresh the cached `serialize_precision` after a lazy ghost initializer runs, so float properties and numeric strings encoded inside that ghost use the updated precision, matching `json_encode()`.

## [0.12.0] - 2026-12-23

### Performance

- JSON lists of records that repeat the previous record's member names in the same order decode without hashing those names again, in `fastjson_decode()`, `fastjson_file_decode()`, `fastjson_pointer_get()`, and `fastjson_merge_patch()`. Decoding ten nine-field order rows (1,669 bytes) to arrays took 2.83 µs instead of 3.78 µs and 9,192 instead of 12,072 bytes of memory, and 1,000 rows 278.5 µs instead of 343.0 µs (median of 3 processes of 101 runs, PHP 8.6.1, Linux x86-64, Intel Xeon @ 2.10GHz). Lists whose records do not repeat names run 2% to 4% more instructions. Decoded values are unchanged.
- Short JSON strings (< 8 KiB) without `JSON_HEX_*` flags now write their quotes, optional leading comma, and object-key colon in a single buffer reserve during `fastjson_encode()`, `fastjson_file_encode()`, and `fastjson_pointer_set()` replacement encoding, resuming escaped tails from the first non-clean byte without rescanning. On PHP 8.3+ builds with Zend's native stack-limit checks, array and declared-property DTO loops also emit strings (when `JSON_NUMERIC_CHECK` is unset) and simple scalars (`int`, `bool`, `null`) directly. In `bench/perf_ideas.php` (5 interleaved runs, Intel Xeon Linux x86-64, PHP 8.4.27), `encode JsonSerializable` took 21.31 µs instead of 30.50 µs (-30.1% time), `pretty encode broad` 176.48 µs instead of 219.72 µs (-19.7% time), and `pretty encode deep` 8.42 µs instead of 9.73 µs (-13.5% time); output and error handling are unchanged.
- On SSE2 builds, JSON string writers copy an eight-byte clean ASCII tail together when 8–15 bytes remain after any full vector copies. Encoding 512 mixed shipment records took 61.90 µs instead of 75.15 µs on Intel Xeon Platinum 8573C Linux x86-64 (PHP 8.4.28); output is unchanged.
- JSON Pointer paths starting with `/` and containing at most 16 segments and no `~` now split directly into the inline segment buffer for `fastjson_pointer_get()`, `fastjson_pointer_exists()`, and `fastjson_pointer_set()`. Reading a five-segment shipping configuration path took 159.64 ns instead of 256.86 ns on AMD EPYC 9V74 Linux x86-64 (PHP 8.4.28). Escapes, depth checks, and results are unchanged.
- Compact JSON writes an integer and its preceding comma together when encoding packed PHP lists on PHP 8.3+ builds with Zend's native stack limit checks. This applies to `fastjson_encode()`, `fastjson_file_encode()`, and `fastjson_pointer_set()` replacement values. Encoding a column of 16,384 signed telemetry offsets took 43.32 µs instead of 54.46 µs (AMD EPYC 9V74 Linux x86-64, PHP 8.4.28); output is unchanged.
- With `JSON_PRETTY_PRINT`, `fastjson_encode()`, `fastjson_file_encode()`, and `fastjson_pointer_set()` replacement values write integer, Boolean, and null PHP array items directly on PHP 8.3+ builds with Zend's native stack-limit checks. Encoding a list of 100,000 integers took 0.78 ms instead of 0.92 ms, and 65,536 flags with occasional nulls 0.30 ms instead of 0.39 ms (median of 301 runs, Linux x86-64, Intel Xeon Processor @ 2.7 GHz, PHP 8.3.6). Output is unchanged.
- Compact packed lists write null and boolean values directly on PHP 8.3+ builds with Zend native stack-limit checks. Encoding 8,192 availability flags with occasional nulls took 16.33 µs instead of 61.67 µs on Linux x86-64 (PHP 8.4.28). Output is unchanged.
- Compact JSON encoding writes integers in packed PHP lists directly on PHP 8.3+ builds with Zend's native stack-limit checks. Both `fastjson_encode()` and `fastjson_file_encode()` use the path. Encoding a page of 8,192 integer IDs took 43.17 µs instead of 64.74 µs; output and error handling are unchanged.
- Compact JSON encoding writes the initial integer, Boolean, or null values directly for non-packed associative PHP arrays with at least 16 entries on builds with Zend's native stack-limit checks. Encoding 8,192 inventory availability flags keyed by SKU took 89.23 µs instead of 165.59 µs on AMD EPYC 9V74 Linux x86-64 (PHP 8.4.28). Output is unchanged.
- Encode, decode, validate, JSON Pointer, and merge-patch calls do less work per value: clean ASCII is copied 16 bytes at a time with SSE2 or NEON, integers are written without division, short inputs and every `fastjson_validate()` call parse in a stack buffer instead of the Zend heap, and decoded object keys are shared through a per-thread table. Output is unchanged, except that `fastjson_pointer_set()` with the root pointer `""` now reports the first error `fastjson_decode()` would report for invalid input.
- Decoding long flat arrays that start with numbers avoids per-element sibling offset lookups and stores common numbers directly in the PHP array. Decoded values are unchanged.
- Flat decoded arrays of at least 16 values can share repeated 4–15-byte strings when their first values select the grouped or alternating string path and no UTF-8 ignore/substitute flag is set. Decoding 8,192 alternating four-byte order statuses took 84.26 µs instead of 116.36 µs and used 352,376 instead of 614,456 bytes of peak PHP memory on AMD EPYC 9V74 Linux x86-64 (PHP 8.4.28). Values are unchanged.
- Decoding integers outside PHP's native integer range but still within yyjson's signed or unsigned 64-bit number range with `JSON_BIGINT_AS_STRING` reuses the existing decimal writer. Decoding 8,192 unsigned 64-bit shipment IDs took 464.15 µs instead of 819.46 µs (AMD EPYC 9V74 Linux x86-64, PHP 8.4.28). Decimal strings and decoded types are unchanged.
- The decode walker writes signed integers that fit in a PHP int directly in flat arrays of at least 16 items whose first four values are numbers or whose first four are booleans. Decoding a column of 16,384 negative telemetry offsets with `fastjson_decode()` took 99.5 µs instead of 115.0 µs on AMD EPYC 9V74 Linux x86-64 (PHP 8.4.28). Decoded types and big-integer handling are unchanged.
- The decode walker writes boolean and null values directly in flat arrays with at least 16 elements when the first four are booleans or the first four are numbers. Decoding 65,536 availability flags with occasional nulls took 0.381 ms instead of 0.468 ms on AMD EPYC 9V74 Linux x86-64 (PHP 8.4.28). Decoded values are unchanged.
- With `JSON_PRESERVE_ZERO_FRACTION` and default `serialize_precision=-1`, `fastjson_encode()` and `fastjson_file_encode()` write exactly integral doubles below 2^53 in magnitude directly as decimal digits and `.0` (at most `PHP_INT_MAX` in magnitude on 32-bit builds; negative zero keeps its own path). Encoding 8,192 whole-number sensor readings took 69.93 µs instead of 105.53 µs on AMD EPYC 9V74 Linux x86-64 (PHP 8.4.28). Output is unchanged.
- `fastjson_encode()`, `fastjson_file_encode()`, and `fastjson_pointer_set()` with `JSON_HEX_TAG`, `JSON_HEX_AMP`, `JSON_HEX_APOS`, or `JSON_HEX_QUOT` skip the escape rewrite for strings that hold none of the characters those flags replace. With all four flags, encoding 200 short strings took 3.0 µs instead of 5.6 µs, and 100 three-field objects 6.4 µs instead of 9.0 µs (median of 301 runs of 500 calls, Linux x86-64, Intel Xeon @ 2.30GHz). Output is unchanged.
- `fastjson_merge_patch()` indexes new members in one hash-table operation and reuses the resolved slot for adjacent duplicates in indexed objects. Applying a patch to an 8,192-key inventory took 874.48 µs instead of 984.99 µs on PHP 8.4.28, AMD EPYC 9V74 Linux x86-64. Member order and values are unchanged.
- Indexed object merges in `fastjson_merge_patch()` size the result after accounting for replacements and deletions, rather than summing both input sizes. Applying a patch that removed three quarters of 8,192 inventory keys used 3,637,304 instead of 4,210,744 bytes of incremental peak PHP memory on AMD EPYC 9V74 Linux x86-64 (PHP 8.4.28). Output is unchanged.
- When neither UTF-8 repair flag is set, the decode walker shares equal strings of the sampled length in flat arrays of at least 16 values whose first two strings are identical and 16–128 bytes long. Decoding a grouped column of 8,192 inventory labels used 1,606,096 instead of 2,240,976 bytes of incremental peak PHP memory on AMD EPYC 9V74 Linux x86-64 (PHP 8.4.28). Decoded values are unchanged.
- With UTF-8 repair disabled, decoding flat arrays of at least 16 values reuses two recent strings when the first four are alternating, equal-width strings of 16–128 bytes. Decoding 8,192 alternating dispatch labels with `fastjson_decode()` used 1,794,264 instead of 2,449,464 bytes of incremental peak PHP memory on AMD EPYC 9V74 Linux x86-64 (PHP 8.4.28). Values are unchanged.
- `fastjson_pointer_set()` writes compact strings that need no escapes together with their separators. A 2,000-order document with `JSON_UNESCAPED_SLASHES | JSON_UNESCAPED_UNICODE` took 289 µs instead of 334 µs (median of 301 calls, Linux x86-64, Intel Xeon @ 2.30GHz, PHP 8.3.6); default flags took 327 µs instead of 348 µs. Output is unchanged.

### Changed

- Bundled yyjson is now upstream master `a20d571`, with local patches P-002 through P-010 re-applied.

### Fixed

- On PHP 8.4+, direct calls to `fastjson_decode()`, `fastjson_validate()`, `fastjson_pointer_get()`, `fastjson_pointer_exists()`, and `fastjson_merge_patch()` with two or three arguments no longer read freed memory when converting one argument (a `__toString()` method, or an error handler run for a deprecation or warning) reassigns the variable passed as another argument. Every argument now keeps the value it had at the call, as in a dynamic call.
- Resetting a lazy proxy from a callback that runs while `fastjson_encode()` walks that proxy's properties no longer reads the released real instance. The stored properties it started with are encoded.
- A lazy object whose initializer drops the last reference to it is no longer read after it is freed while `fastjson_encode()` scans the values that follow an encode error.
- Without `JSON_PARTIAL_OUTPUT_ON_ERROR`, `fastjson_encode()`, `fastjson_file_encode()`, and `fastjson_pointer_set()` values report the error `json_encode()` stops at inside a container deeper than `$depth`, such as malformed UTF-8, a resource, recursion, or a non-backed enum, instead of `JSON_ERROR_DEPTH`. A `JsonSerializable` object in that subtree still ends the check with the depth error. A malformed member name stops the check on PHP 8.4.28+, 8.5.13+ and 8.6, and on earlier releases the next error or the depth error replaces it, as `json_encode()` does on each version.
- Avoid Zend depth-range deprecation warnings when building on PHP 8.7, without changing depth validation or error handling.
- `fastjson_file_decode()` on a directory now fails with `Failed to read file` instead of reporting the parse error `input length is 0`, so it no longer throws under `JSON_THROW_ON_ERROR`.
- In object mode, `fastjson_decode()`, `fastjson_file_decode()`, `fastjson_pointer_get()`, and `fastjson_merge_patch()` report `JSON_ERROR_DEPTH`, as `json_decode()` does, when the value under a NUL-prefixed key such as `"\u0000a"` nests deeper than `$depth`, instead of `JSON_ERROR_INVALID_PROPERTY_NAME`.
- `fastjson_last_error_info()` reports the right line and column when the error follows an accepted invalid UTF-8 lead byte (`JSON_INVALID_UTF8_IGNORE`, `JSON_INVALID_UTF8_SUBSTITUTE`, or a relaxed comment).
- Truncated input after a lone low surrogate escape now reports `invalid high surrogate in string` (`JSON_ERROR_UTF8`) at the escape, not `unexpected end of data` (`JSON_ERROR_SYNTAX`).
- With `FASTJSON_DECODE_RELAXED`, an unclosed comment before the first value now reports `unexpected end of data`, as one after a value does, not `unclosed multiline comment`.

## [0.11.0] - 2026-11-20

### Performance

- Strings with non-ASCII text are validated 16 bytes at a time with SSSE3 on x86-64 or NEON on ARM64: on Chinese or Russian text, `fastjson_validate()` runs about 1.8-2.2x faster, `fastjson_decode()` 1.2-1.4x, and `fastjson_encode()` with `JSON_UNESCAPED_UNICODE` about 2x; default encoding is 3-23% faster depending on how long the non-ASCII runs are. ASCII-only encoding is about 1.5% slower.
- Reuse the verified ASCII prefix when measuring exact output sizes for large JSON strings, avoiding a redundant byte-by-byte scan before a late escape or UTF-8 character.
- `fastjson_pointer_set()` no longer calls `zend_strtod()` on every untouched real to check for overflow. For plain decimal reals, it skips conversion when the integer-digit count (excluding leading zeros) is at most 308 and that count plus the signed exponent is at most 308. This sufficient condition does not cover every finite real: `0.01e309` still goes through `zend_strtod()`. The original float-heavy corpus measurements took 15–70% less time (`canada.json` 20.2 → 6.2 ms); output and errors are unchanged.

### Changed

- Bundled yyjson is now upstream master `be9bd74`, with local patches P-002 through P-010 re-applied.
- Remove the unused internal unlimited JSON Pointer resolver and simplify the shared depth-check path. PHP APIs and pointer limits are unchanged.

- Linux and macOS prebuilt binaries are built against PHP 8.4.27 and 8.5.12 instead of 8.4.1 and 8.5.0, so they include the memory-limit stop under Fixed, and require PHP 8.4.27+ or 8.5.12+ (8.6 binaries stay on 8.6.0). This reverses the 0.10.2 oldest-patch build. On an earlier patch the extension refuses to start with the warning below; PIE still selects the prebuilt binary there, so upgrade PHP or build from source on those patches.
- On Linux and macOS with PHP 8.3+, the extension refuses to start when the running PHP is an older patch release than the one it was compiled against, with a startup warning naming both versions, instead of loading and later ending the process with an undefined-symbol error. PHP reports `Unable to start fastjson module` and exits; install a build for the running PHP version or build from source. Windows builds skip the check, since Windows resolves a missing import when the DLL loads.

- `fastjson_encode()` and `fastjson_file_encode()` throw `ValueError` when `$depth` is outside the int range, on every supported PHP version, matching the `json_encode()` check added in php-src GH-23589. Previously such a depth made every container fail with a depth error while a scalar still encoded.

### Fixed

- `fastjson_pointer_set()` reports a number whose exponent has no digits, such as `[1e]`, with the same message, position, and error code as `fastjson_decode()` (`no digit after exponent sign` at the exponent, or `JSON_ERROR_UTF8` when the byte there is malformed UTF-8), including the `JsonException` code. Previously it reported a position one byte later, or `unexpected end of data` when only one byte followed the number, as in `[1e]`.
- On PHP 8.2.35+, 8.3.36+, 8.4.27+, 8.5.12+, and 8.6, which defer memory-limit errors until an internal call returns, decoding, encoding, `fastjson_pointer_get()`, `fastjson_pointer_set()`, and `fastjson_merge_patch()` no longer keep allocating after `memory_limit` is crossed. Previously a large or amplifying input ran to PHP's hard limit (by default twice `memory_limit`), which ends the process with exit status 137 without running shutdown functions; under FrankenPHP that kills the whole server. PHP now reports its usual memory-limit fatal error. The check is compiled in only when fastjson is built against those PHP versions' headers (they define `ZEND_HAS_OOM`); the prebuilt binaries are, see Changed. Peak memory can still exceed `memory_limit` by the allocation in flight, such as one output-buffer growth, and a single allocation larger than the room left below the hard limit, such as encoding one very large string, still ends the process.
- A malformed escape in a JSON string (a backslash followed by anything other than `"\/bfnrt` or `u` plus four hex digits, such as `"\x"` or `"\u12"`) now reports `JSON_ERROR_SYNTAX`, as `json_decode()` does, instead of `JSON_ERROR_UTF8`. This applies to `fastjson_decode()`, `fastjson_validate()`, `fastjson_file_decode()`, the pointer helpers and `fastjson_merge_patch()`, including the `JsonException` code. An unpaired surrogate escape still reports `JSON_ERROR_UTF8`.
- `fastjson_decode()` no longer reads an uninitialized byte when `JSON_INVALID_UTF8_IGNORE` removes every byte of an object key. The key still decodes as `""`, matching `json_decode()`.

### Build

- Prebuilt binaries for PHP 8.6: Linux glibc (x86_64, arm64) and macOS (arm64) `.so` files built against PHP 8.6.0, and Windows x64 TS/NTS DLLs.

## [0.10.2] - 2026-10-26

### Fixed

- The 0.10.1 prebuilt Linux and macOS binaries failed on PHP 8.4 releases before 8.4.27 and PHP 8.5 releases before 8.5.12 with `undefined symbol: smart_str_ferealloc`, because they were compiled against newer PHP headers. Prebuilt binaries are now compiled against the oldest patch release of each PHP minor, and the release workflow rejects a binary that imports a symbol that release does not export. Source builds were unaffected.

## [0.10.1] - 2026-10-26

### Changed

- Bundled yyjson is now upstream master `2c9c76a`; none of its changes since `a84070f` alters decode, encode, or validate results.

### Performance

- Reject JSON Pointers above the segment or depth limit before allocating their segment plan, while preserving malformed-escape error precedence.

### Fixed

- Honor `serialize_precision=0` when encoding negative zero, including file output and JSON Pointer replacements.
- Honor changes to `serialize_precision` made by `JsonSerializable` callbacks and property hooks during encoding, including subsequent doubles and numeric strings.
- Documented existing file helper behavior: `fastjson_file_encode()` encodes before opening the destination, so an encode failure that produces no JSON does not create or truncate the file, and it returns a boolean, not a byte count. `fastjson_file_decode()` reports I/O failures separately from parse failures. This is a documentation correction; behavior is unchanged.

- Scale benchmark hero bars to their labeled axis maximum, including the historical HTML baseline, without changing the reported measurements.
- Correct the benchmark page's validate memory bars, which compared KB and MB values without converting units, and its description of the ext/json validate measurement, which uses `json_validate()`.

## [0.10.0] - 2026-10-13

### Changed

- Bundled yyjson is now upstream master `a84070f` (after 0.13.0), with two incremental-reader fixes, ibireme/yyjson#315 and 332be7a, the second of them security-relevant; fastjson does not call that reader and no longer compiles it.
- yyjson's file I/O and JSON Pointer, Patch, and Merge Patch functions, which fastjson does not call, are no longer compiled into the module.
- `fastjson_encode()` and `fastjson_file_encode()` give `JSON_PARTIAL_OUTPUT_ON_ERROR` precedence over `JSON_THROW_ON_ERROR`, like ext/json: with both flags they no longer throw `JsonException`, and they publish the encoding error or clear it on success.
- Prebuilt macOS arm64 binaries are now built on macOS 15 and need macOS 15 or later, because setup-php no longer installs PHP on the macOS 14 runners. On older macOS, build from source with phpize.
- `fastjson_validate()` now takes 0.47-0.90x the time of a full parse instead of 1.1-1.9x (Neoverse-N1), from in-place number reads and faster string and whitespace scanning in vendor patch P-009.

### Fixed

- Decimal numbers with 770 or more integer digits and a fraction could decode one double too high; they now round correctly (ibireme/yyjson#314).
- `fastjson_pointer_get()` and `fastjson_pointer_exists()` now match document member names using decode's UTF-8 sanitization flags and reject target names that become duplicates after sanitization. `JSON_INVALID_UTF8_SUBSTITUTE` takes precedence when both UTF-8 flags are set.
- Documented existing decode depth behavior: `fastjson_decode()` and `fastjson_file_decode()` apply `$depth` after parsing, so the limit does not bound parser memory or CPU time. This is a documentation correction; parsing behavior is unchanged.
- Clarify `fastjson_validate()` documentation: the depth cap is checked after parsing, not an early-exit or memory bound, and deep inputs or long trailing numbers can allocate temporary storage.
- `fastjson_merge_patch()` selects the last duplicate member at each merged object boundary before checking result depth, including small objects whose discarded values exceed `$depth`.
- `fastjson_file_encode()` returns `false` with "Failed to write file" when the stream accepts every write but its flush fails, instead of reporting success.

### Security

- Fixed a use-after-free in `fastjson_encode()` and `fastjson_file_encode()` when a property hook or nested `JsonSerializable` callback detaches the object being encoded.
- Fixed a use-after-free when a userspace stream's write or flush callback closes the stream during `fastjson_file_encode()`.
- Fixed a use-after-free when a userspace stream's read or eof callback closes the stream during `fastjson_file_decode()`.

## [0.9.0] - 2026-09-29

### Changed

- Bundled yyjson is 0.13.0; lowercase `\uXXXX` now uses upstream `YYJSON_WRITE_LOWERCASE_HEX`, retiring patch P-001.
- `fastjson_validate()` reads the input in place and tracks depth during the parse: it avoids the input-sized copy and value tree and runs ~30% fewer instructions (nesting and long trailing numbers can still need temporary storage).
- Decode shares repeated object-key strings (up to 64 bytes, inputs of 4 KiB+): key-heavy documents peak ~15% lower and decode 3-4% faster, while mostly unique or 256+ distinct names cost 3-5%.
- `fastjson_file_decode()` frees the file contents before building the result, lowering its peak 9-33%.
- Encode writes escaped strings of 8 KiB+ in 2 KiB chunks instead of a 6x reserve; a 1 MiB string with ordinary escaping peaks 59-83% lower.

### Fixed

- The "trailing comma is not allowed" error position now points at the comma itself, in decode, validate, pointer, and merge-patch calls.
- `fastjson_validate()` no longer accepts a trailing comma after container elements, such as `[[],]` or `[{"a":1},]`.
- On 32-bit builds, the validate-only reader's stack growth no longer overflows its allocation size at depth 2^28 (vendor patch P-006).
- Restore decoder and pointer error state after partial-output and throw-mode replacement failures.
- `fastjson_validate()` reports "expected a string key" and "expected ':' after key" like `fastjson_decode()`.

## [0.8.0] - 2026-09-03

### Added

- `Fastjson\JsonException`, owned by the extension and used for `JSON_THROW_ON_ERROR` when `ext/json` is absent (previously fell back to `\Exception`, which `catch (JsonException)` misses).
- `fastjson_pointer_set()`/`_get()` reject pointers with more than 4096 segments, and `pointer_get` enforces `$depth` on the resolved path.

### Fixed

- `fastjson_encode()` honors `serialize_precision` for doubles instead of always emitting the shortest round-trip form.
- `fastjson_validate()` enforces `$depth` on the success path like `ext/json`.
- A successful `fastjson_encode()`/`fastjson_file_encode()` under `JSON_THROW_ON_ERROR` no longer leaks a nested callback's error state into `fastjson_last_error()`.
- `fastjson_file_encode()` loops short `php_stream_write()` results to completion and reports `php_stream_close()` failures instead of leaving silently truncated files.
- The `1e309`-to-`INF` retry keys on the yyjson error code instead of the vendor message wording; the contract is pinned in `scripts/verify-yyjson-patches.sh`.
- `fastjson_merge_patch()` keeps applying `$depth` to the effective result: a deep branch the patch discards no longer fails the call.
- Post-hard-error encode cleanup no longer re-invokes `JsonSerializable::jsonSerialize()` or property hooks, and a later `INF` can no longer overwrite the recorded first error. Deliberate divergence, pinned in tests: values `ext/json` would visit after `INF` (e.g. a later `Probe` object) are now skipped, and the first error stands where `ext/json` would report the later one.
- Release workflow runs the full test gate on the release checkout before uploading prebuilt binaries; macOS build fails on warnings like Linux; ASAN covers PHP 8.1-8.5 (8.6 has no upstream php-src branch yet).

### Changed

- `SECURITY.md` supported-versions table and benchmark headline numbers corrected.

## [0.7.0] - 2026-07-26

### Added

- `FASTJSON_ERROR_INVALID_PROPERTY_NAME`, reported when a JSON object key decodes to a name `stdClass` cannot carry (`{"\u0000x":1}`), matching `json_decode()`'s `JSON_ERROR_INVALID_PROPERTY_NAME`. The associative-array form still accepts the key.
- `FASTJSON_ERROR_STATE_MISMATCH`, `FASTJSON_ERROR_CTRL_CHAR`, and `FASTJSON_ERROR_UTF16`, for numeric parity with the matching `JSON_ERROR_*` codes so one `switch` covers both extensions. fastjson does not return these three itself; it reports a raw control character or a lone surrogate as `FASTJSON_ERROR_UTF8`.

### Fixed

- `fastjson_encode()`, `fastjson_file_encode()`, and replacement encoding in `fastjson_pointer_set()` now publish the outer operation's final error state after nested callbacks or destructors call fastjson recursively. Calls combining `JSON_PARTIAL_OUTPUT_ON_ERROR` and `JSON_THROW_ON_ERROR` still preserved the previous error state in this release, unlike ext/json.
- `fastjson_file_encode()` now stops immediately when a userspace stream wrapper throws from `stream_close()`, keeping that exception primary and preserving the applicable error-state contract.
- `fastjson_decode()` and `fastjson_validate()` no longer reject a string that carries both a backslash escape and invalid UTF-8 under `JSON_INVALID_UTF8_IGNORE`/`SUBSTITUTE`. `"\/\xFFe"` was reported as `unexpected control character in string`; it now decodes to `/e` like `json_decode()`. Raw control characters are still rejected (vendor patch P-004).
- After a non-finite number without `JSON_PARTIAL_OUTPUT_ON_ERROR`, the walk that looks for a later error now stops where `ext/json` stops. `fastjson_encode([[INF, "\xB1\x31"], INF])` reported `JSON_ERROR_INF_OR_NAN` where `json_encode()` reports `JSON_ERROR_UTF8`, and `JsonSerializable::jsonSerialize()` could run on values `ext/json` never reaches.
- `fastjson_pointer_get()` and `fastjson_pointer_exists()` reject a pointer whose traversed path is made ambiguous by duplicate object members instead of silently selecting the first, while full decode keeps `ext/json`'s last-wins behaviour. Duplicates away from the path are still accepted.
- `fastjson_pointer_set()` preserves untouched number lexemes byte-for-byte, so large integers, `-0`, and trailing-zero forms survive a set elsewhere in the document, and replacement values are spliced without an encode/parse/write round trip that normalised `-0`.
- `fastjson_pointer_set()` validates pointer syntax, traversal, and the settable location before serialising the replacement, so a malformed or non-settable pointer no longer invokes `JsonSerializable` callbacks first.
- `fastjson_pointer_set()` and `fastjson_merge_patch()` apply `$depth` to the effective result rather than to input branches the operation discards.
- `fastjson_file_decode()` reports a read failure when a stream wrapper returns a terminal error after valid JSON while also reporting EOF, instead of decoding the bytes read so far.
- `fastjson_file_decode()` ignores a stream wrapper's declared size for non-stdio streams, so a wrapper claiming 64 MiB for an 11-byte body can no longer exhaust `memory_limit`.
- The `JsonSerializable` recursion guard is released before the `jsonSerialize()` result is destroyed, so a destructor that re-enters encoding no longer sees a false `JSON_ERROR_RECURSION`.

### Performance

Measured against 0.6.0 on PHP 8.4 release builds (x86_64; aarch64 where noted).

- `fastjson_merge_patch()` is ~95% faster on a 2,000-key merge: the mutable result is walked into zvals directly instead of being copied into an immutable document first, and duplicate-heavy objects use a hash index rather than repeated linear lookups.
- Large clean-ASCII `fastjson_encode()` is 32–66% faster (256 KiB – 1 MiB); a large string whose first escape appears late reuses the clean prefix instead of rescanning (`encode_late_quote_512k` −70%).
- Tolerant decode (`JSON_INVALID_UTF8_IGNORE`/`SUBSTITUTE`) is 20–64% faster on clean input: vendor patch P-005 tags strings the parser saw as malformed, so the sanitising walker only runs when it is needed.
- Packed-array decode is ~22% faster and object decode ~11% faster (Zend packed fill, pre-sized `stdClass` property tables).
- `fastjson_pointer_set()` is 42–66% faster depending on shape, and parse-error position reporting on ASCII input is ~51% faster.
- Top-level `null`, `true`, integer, and double encoding skip the `smart_str` buffer entirely (35–43% faster).
- `fastjson_file_decode()` is ~7% faster on a 16 MiB document.
- A non-finite number without `JSON_PARTIAL_OUTPUT_ON_ERROR` frees the buffered output immediately instead of accumulating a tail it will discard: `[INF, <32 MiB string>]` drops from 33.5 MB of extra peak memory to zero.
- The exact-size preflight for very large strings now starts at 8 MiB rather than 1 MiB. Below that the writer takes its single-pass path: at 1 MiB the second pass cost more than the reservation it saved (+75% on x86_64, +160% on aarch64 for UTF-8 text).

### Build

- `vendor/yyjson/` local patches P-001 through P-005 are stored as a replayable patch series verified against pristine yyjson 0.12.0 in CI, instead of prose-only descriptions.
- Project metadata verification compares the stub hash embedded in `fastjson_arginfo.h` against `fastjson.stub.php`.
- GitHub Actions workflows pin every action by commit SHA, default to `permissions: {}` with per-job least privilege, disable credential persistence, and verify that a release build checks out the tag it claims. PHP 8.6 joins the source-build matrix.

## [0.6.0] - 2026-07-09

### Fixed

- Fixed a use-after-free encoding an array that a nested `JsonSerializable` mutates through an aliasing `&`-reference; the array is now copied before encoding, as `ext/json` does.
- `JsonSerializable::jsonSerialize()` returning `$this` encodes the object's public properties, matching `ext/json`, instead of a false `JSON_ERROR_RECURSION`.
- `JsonSerializable` no longer charges its serialize call an extra nesting level: a `jsonSerialize()` returning an M-deep value needs `$depth >= M`, as in `ext/json`.
- `fastjson_decode()` and `fastjson_validate()` reject raw control characters in strings under `JSON_INVALID_UTF8_IGNORE`/`SUBSTITUTE`, which relax UTF-8 validity only, matching `ext/json`.
- `fastjson_pointer_set()` fails with `JSON_ERROR_INF_OR_NAN` instead of emitting invalid `Infinity` when the document carries a non-finite number (an untouched `1e309` decoded to `INF`).
- `fastjson_pointer_set()` counts the pointer path against the replacement's depth budget, so its output always re-decodes at the same `$depth`.
- `fastjson_pointer_set()` guards its array-index parser against 32-bit `size_t` overflow, keeping `get`/`set` in agreement.
- `fastjson_pointer_set()` and `fastjson_merge_patch()` reject stack-exhausting nesting with `JSON_ERROR_DEPTH` up front, closing a crash on adversarial deep input.
- `fastjson_pointer_set()`/`_get()` apply their encode/decode flags and `$depth` to the selected value, handle RFC 6901 escapes, and report non-settable paths through the error state.
- `fastjson_file_decode()` fails a truncated stream read instead of decoding the partial bytes.

### Changed

- Clarified the file helper error contract: I/O failures still use `FASTJSON_ERROR_SYNTAX` to stay inside the `JSON_ERROR_*` range, and callers should distinguish them with `fastjson_last_error_msg()`.
- Corrected the file helper docs: a missing or unreadable file fails silently, but an `open_basedir` denial warns like `file_get_contents()`/`file_put_contents()` (behavior unchanged).

### Performance

- `fastjson_pointer_set()` root replacement and `fastjson_merge_patch()` with a non-object patch skip the target depth prewalk, since those paths discard the target after parsing.

### Build

- Pinned the PIE smoke job and local smoke script to explicit PIE and Composer PHAR versions instead of moving `latest` artifacts.
- Hardened CI failure detection so a broken build or a non-loading module can no longer pass as green: `pipefail` on the Linux build, an extension-load guard in the test steps, and runner-status plus leak/bork checks under ASAN.
- `scripts/pie-smoke.sh` exits non-zero when PIE itself fails to install, instead of printing `PASSED` after the manual `phpize` fallback.
- Vendored yyjson carries a new local patch (P-004) that rejects control characters in strings regardless of `ALLOW_INVALID_UNICODE`; re-apply on upgrade (see `vendor/yyjson/PATCHES.md`).

## [0.5.0] - 2026-07-03

### Added

- `fastjson_last_error_pos()` and `fastjson_last_error_info()`: surface the byte offset and 1-based line/column of the most recent parse error (yyjson computed it, fastjson previously discarded it).
- `fastjson_pointer_exists()`: report whether an RFC 6901 JSON Pointer resolves, distinguishing present-but-null from absent, without materializing into PHP.
- `fastjson_pointer_set()`: set the value at an RFC 6901 JSON Pointer and return the re-serialized document.

### Fixed

- JsonSerializable use-after-free when `jsonSerialize()` drops the object's last live reference (bug77843).
- `fastjson_encode()` rejects a `$depth` above `INT_MAX` instead of encoding containers `ext/json` refuses.
- `JSON_PRETTY_PRINT` renders an object with only private/protected properties as `{}` rather than `{\n}`, matching `ext/json`.
- `fastjson_pointer_get()` and `fastjson_pointer_exists()` clear a stale error on an absent pointer under `JSON_THROW_ON_ERROR`, per the documented absent signal.

### Performance

- Pretty-print encode fills deep indentation with a single `memcpy` instead of per-level appends.
- Faster decode/encode on common inputs: ASCII UTF-8 bulk-skip validation, inline bigint formatting, and `JSON_NUMERIC_CHECK` fast-reject of non-numeric strings.

### Build

- Prebuilt `.so` binaries for Linux glibc (x86_64, arm64) and macOS (arm64) on PHP 8.4/8.5, published as release assets; PIE installs these instead of source-building on those targets.

## [0.4.0] - 2026-06-11

### Added

- `fastjson_pointer_get(string $json, string $pointer, ?bool $associative = null, int $depth = 512, int $flags = 0): mixed`: read a single value from a JSON document by [RFC 6901](https://www.rfc-editor.org/rfc/rfc6901) JSON Pointer (`/users/0/email`; the empty pointer `""` selects the whole document). Only the referenced subtree is materialized into PHP. A missing path or malformed pointer returns null with the error state left clear (not a JSON error); a parse error returns null with `fastjson_last_error()` set, or throws under `JSON_THROW_ON_ERROR`. `$associative`, `$depth`, and `$flags` (including `FASTJSON_DECODE_RELAXED`) match `fastjson_decode()`.
- `fastjson_merge_patch(string $target, string $patch, ?bool $associative = null, int $depth = 512, int $flags = 0): mixed`: apply an [RFC 7396](https://www.rfc-editor.org/rfc/rfc7396) JSON Merge Patch and return the merged document as a PHP value. Objects merge recursively, a non-object patch replaces the target wholesale, and a `null` member deletes the corresponding key. It returns a PHP value rather than a string, so all JSON output goes through `fastjson_encode()`; pass the result to it for byte-consistent JSON. A parse error in either operand returns null with `fastjson_last_error()` set, or throws under `JSON_THROW_ON_ERROR`.
- `FASTJSON_DECODE_RELAXED` decode flag: tolerate the JSONC subset that `ext/json` rejects: line (`//`) and block (`/* */`) comments, trailing commas, and a leading UTF-8 BOM. fastjson-only; there is no `JSON_*` counterpart. Well-formed JSON decodes identically with or without the flag. Pass it in `$flags`, e.g. `fastjson_decode($jsonc, true, 512, FASTJSON_DECODE_RELAXED)`. The parser handles these through yyjson's `ALLOW_COMMENTS | ALLOW_TRAILING_COMMAS | ALLOW_BOM` read flags, with no pre-pass scrubber.
- PHP 8.1 support (lowered the minimum from 8.3).
- `fastjson_file_decode()` and `fastjson_file_encode()`: read or write a JSON file in one call, replacing `fastjson_decode(file_get_contents($f), ...)` and `file_put_contents($f, fastjson_encode(...))`. Signatures mirror the in-memory functions, so `$flags` and `$depth` behave identically:
  - `fastjson_file_decode(string $filename, ?bool $associative = null, int $depth = 512, int $flags = 0): mixed`
  - `fastjson_file_encode(string $filename, mixed $value, int $flags = 0, int $depth = 512): bool`

  Both read and write through the PHP streams layer with the request default stream context, so stream wrappers, `open_basedir`, and `stream_context_set_default()` apply, matching `file_get_contents()`/`file_put_contents()`. A missing or unreadable file fails silently (no warning): `fastjson_file_decode()` returns null with `fastjson_last_error()` set, `fastjson_file_encode()` returns false. An `open_basedir` denial is the exception: like `file_get_contents()`/`file_put_contents()`, it emits the stream layer's `open_basedir` warning in addition to the null/false return. An empty file decodes like `fastjson_decode("")`. `JSON_THROW_ON_ERROR` throws on JSON parse/encode errors but not on filesystem errors. Implements [php-src#22137](https://github.com/php/php-src/issues/22137).

## [0.3.0] - 2026-05-19

### Fixed

- Use-after-free in `fastjson_encode` for PHP 8.4 objects whose property has a SET hook but no GET hook and is not virtual. The engine's trivial-read fast path returns a borrowed pointer to the backing field, and the encoder released a refcount it never owned, freeing the backing zend_string while the object still pointed at it. ASAN regression added. Surfaced by `/codesage-review` (fnd_f77a591f).
- 32-bit `zend_long` overflow in `dw_emit_double`'s integer-valued-double shortcut. On 32-bit PHP, `fastjson_encode(1e10)` could emit INT32-saturated garbage instead of a valid JSON number; the shortcut bound is now gated on `SIZEOF_ZEND_LONG`. Surfaced by `/codesage-review` (fnd_23254098).
- ext/json parity for integer-valued doubles between `1e15` and `1e17`. The double shortcut bound was `1e15`, so `fastjson_encode(1e16)` fell through to yyjson's REAL writer and emitted `"10000000000000000.0"` while `json_encode(1e16)` emits `"10000000000000000"`. The 64-bit bound now widens to a strict `< 1e17`, matching the cutoff where `php_gcvt` itself switches to scientific notation. `1.5e16`, `2.5e16`, `9.99e16`, and the negative range round-trip byte-identically to `json_encode`.

### Performance

- `JSON_HEX_TAG`/`HEX_AMP`/`HEX_APOS`/`HEX_QUOT` scan first and skip the rewrite and temp allocation when no candidates exist. When candidates exist, growth is reserved exactly (5 extra bytes per hit) instead of the 6× worst case. Benchmark: ~4× speedup on the no-hit case (532 µs → 125 µs on 1k strings); ~13% regression on the all-hit case from the extra scan pass. (CR-002)
- `fastjson_decode` with `JSON_INVALID_UTF8_IGNORE` / `SUBSTITUTE` scans each string and object key with a no-allocation UTF-8 validator first and runs the sanitizer only on strings that need replacement, so valid UTF-8 input skips the per-string allocation and copy. Benchmark: ~36% speedup on object-heavy clean-UTF-8 decode with IGNORE (964 µs → 612 µs). (CR-003)
- `dw_emit_double`'s integer-valued-double shortcut checks the cheap range bound before calling `floor()`. Non-integer or out-of-range doubles in number-heavy arrays no longer call libm per element. (CR-004)

## [0.2.1] - 2026-05-11

### Build

- Added `config.w32` so the php-windows-builder action can build
  Windows DLLs. 0.2.0 shipped without one and the
  `release-windows.yml` workflow couldn't compile the extension.
  No source changes; identical behavior to 0.2.0 on every platform.

## [0.2.0] - 2026-05-11

### Added

- `JSON_INVALID_UTF8_IGNORE` and `JSON_INVALID_UTF8_SUBSTITUTE` honored
  on both encode and decode, with ext/json-matching semantics: IGNORE
  strips invalid bytes, SUBSTITUTE replaces with U+FFFD. Encode follows
  `php_next_utf8_char`'s UTR-36 maximal-subpart advance rule; decode
  does per-byte advance, mirroring ext/json's parser state machine.
  Both sides also reproduce ext/json's asymmetric precedence when both
  bits are set (encode prefers IGNORE, decode prefers SUBSTITUTE).
  Decode uses a separate sanitizing walker only when a flag is set,
  so the no-flag path has no extra branches.

### Fixed

- `JSON_HEX_QUOT` produced unterminated JSON for strings ending in `\`.
  The post-write substitution scan misread the second byte of an
  escaped `\\` followed by the closing `"` as a `\"` escape. The
  scan now walks JSON escape sequences explicitly.
- The encoder read virtual properties without a get hook (PHP 8.4);
  `dw_emit_object` now skips them like ext/json.
- `fastjson_validate` now classifies a non-ASCII parse-error byte as
  `JSON_ERROR_UTF8` only when the bytes are malformed UTF-8. Valid
  UTF-8 sequences that aren't valid JSON (e.g. bare `é` at top level)
  stay `JSON_ERROR_SYNTAX`, matching ext/json. The same fix applies
  to decode.
- `fastjson_validate("", -1)` now short-circuits to `false` (matching
  ext/json) instead of raising `ValueError` before the empty-input
  check.
- `-0.0` now encodes as `"-0"` (or `"-0.0"` with `PRESERVE_ZERO_FRACTION`)
  instead of `"0"`. The integer-valued-double shortcut dropped the
  sign.
- `last_error` is cleared before an argument `ValueError` raises on
  bad `$depth`, in both `fastjson_decode` and `fastjson_validate`
  (matches ext/json's `json_decode` / `json_validate` contract).

### Build

- Vendored yyjson symbols no longer leak into the .so dynamic table.
  yyjson's per-symbol `__attribute__((visibility("default")))`
  overrode `-fvisibility=hidden`; the build now passes `-Dyyjson_api=`
  so the macro's `#ifndef` guard skips that branch. `nm -D
  modules/fastjson.so | grep -v get_module` now returns nothing.

### Tests

- ~14 previously-skipped ext/json upstream tests now pass under the
  fastjson harness, mostly from the `JSON_INVALID_UTF8_*` work
  (`json_encode_invalid_utf8`, `json_decode_invalid_utf8`, `bug43941`,
  `bug55543`, `bug61978`, `bug63737`, `bug68567`, `bug72787`,
  `bug73991`). New tests cover the fixes: `encode_hex_flags.phpt`,
  `encode_virtual_no_get.phpt`, `error_cleared_on_value_error.phpt`,
  `invalid_utf8_flags.phpt`. Extended: `validate_utf8.phpt`,
  `validate_depth.phpt`, `encode_preserve_zero_fraction.phpt`.

## [0.1.0] - 2026-05-10

Initial release. Fast JSON encode, decode, and validate for PHP 8.3+,
backed by yyjson 0.12.0.

### Added

- `fastjson_encode(mixed $value, int $flags = 0, int $depth = 512): string|false`.
  One-stage encoder that writes zvals directly into a `smart_str` buffer
  with yyjson's primitives for numbers (`yyjson_write_number`) and
  strings (`yyjson_write_string_to_buf`). Flags honored: `JSON_PRETTY_PRINT`,
  `JSON_UNESCAPED_SLASHES`, `JSON_UNESCAPED_UNICODE`, `JSON_FORCE_OBJECT`,
  `JSON_PARTIAL_OUTPUT_ON_ERROR`, `JSON_HEX_TAG`, `JSON_HEX_AMP`,
  `JSON_HEX_APOS`, `JSON_HEX_QUOT`, `JSON_NUMERIC_CHECK`,
  `JSON_PRESERVE_ZERO_FRACTION`, `JSON_INVALID_UTF8_IGNORE`,
  `JSON_INVALID_UTF8_SUBSTITUTE`, `JSON_THROW_ON_ERROR`.

- `fastjson_decode(string $json, ?bool $associative = null, int $depth = 512, int $flags = 0): mixed`.
  yyjson_doc → zval walker covering null, bool, int, uint (widens to double
  above `PHP_INT_MAX`), float, string, array, object (`stdClass` or
  associative array). Object property tables are filled through
  `Z_OBJPROP_P`, bypassing per-property handler dispatch. Flags honored:
  `JSON_BIGINT_AS_STRING`, `JSON_OBJECT_AS_ARRAY`, `JSON_INVALID_UTF8_IGNORE`,
  `JSON_INVALID_UTF8_SUBSTITUTE`, `JSON_THROW_ON_ERROR`.

- `fastjson_validate(string $json, int $depth = 512, int $flags = 0): bool`.
  Streaming validate via vendor patch P-002 (`YYJSON_READ_VALIDATE_ONLY`):
  no doc tree built, peak memory drops 2.7× vs yyjson's default read path.

- `fastjson_last_error(): int` and `fastjson_last_error_msg(): string`.
  Error codes match `JSON_ERROR_*` int values byte-for-byte; messages are
  yyjson's diagnostics (more descriptive than ext/json's static strings).

- `FASTJSON_ERROR_NONE`, `_DEPTH`, `_STATE_MISMATCH`, `_CTRL_CHAR`, `_SYNTAX`,
  `_UTF8`, `_RECURSION`, `_INF_OR_NAN`, `_UNSUPPORTED_TYPE`,
  `_INVALID_PROPERTY_NAME`, `_UTF16` constants. Values match
  `JSON_ERROR_*`, so callers can use either set.

- `JsonSerializable` and `\JsonException` integration. `jsonSerialize()`
  return values feed back through the encoder; `JSON_THROW_ON_ERROR` raises
  `\JsonException` with `fastjson_last_error()` unchanged (per ext/json's
  contract).

- Depth and stack-overflow guards on encode and decode. `$depth <= 0` or
  `> INT_MAX` raises `ValueError` on decode/validate; encode follows
  ext/json's lazy-fail contract. Stack walks gated on
  `zend_call_stack_overflowed(EG(stack_limit))`, so deeply nested input
  fails with an error instead of crashing the process.

- Bundled yyjson 0.12.0 (MIT) with four local patches in
  `vendor/yyjson/PATCHES.md`:
  - **P-001**: lowercase `\uXXXX` escape table for byte-equality with
    ext/json. Submitted upstream as ibireme/yyjson#263, #264.
  - **P-002**: `YYJSON_READ_VALIDATE_ONLY` flag and `read_root_validate`
    parser entry point. No tree built; aux stack for container tracking.
  - **P-003**: public `yyjson_write_string_to_buf()` wrapper around the
    internal escape-table writer. Required for the one-stage encoder.
    Submitted upstream as ibireme/yyjson#265, #266.
  - **P-004**: reject raw control characters even when invalid-Unicode
    tolerance is enabled, preserving ext/json's UTF-8 flag semantics.

- yyjson allocator (`fastjson_php_alc`) routes malloc/realloc/free
  through Zend's `emalloc`/`erealloc`/`efree`, so JSON allocations count
  against `memory_limit` and are freed at request end.

- Benchmark harness at `bench/` measuring encode + decode + validate vs
  ext/json on the simdjson_php canonical corpus (15 large + 6 small files,
  14.81 MB total). On i9-13950HX with release builds of both PHP and
  fastjson: decode 2.66×, encode 6.06×, validate 5.10× vs ext/json on
  large-corpus aggregate. Per-file numbers and reproduction recipe at
  `bench/README.md` and `bench/baseline.md`.

- Compat harness at `tests/upstream-json/`: 53 rewritten phpt tests from
  `php-src/ext/json/tests/*.phpt` run alongside fastjson's native suite.
  `tests/upstream-json/.skiplist` categorizes every upstream test fastjson
  does not target byte-for-byte. Re-sync via
  `scripts/sync-upstream-json-tests.sh` after PHP upgrades.

### Tradeoffs

- Decode and validate hold the yyjson doc in memory alongside results.
  Decode peak ≈ 1.7× ext/json. Validate peak ≈ 101× ext/json's streaming
  validator (constant ~80 bytes); P-002 cuts yyjson's stock read path
  by 2.7×.
- Encode is one-stage; peak ≈ 1.06× ext/json.

### Known divergences from ext/json

- Double notation can differ while preserving the same value: fastjson
  emits `100000000000000000.0`, `1e22`, `0.00001`, `1e-7`, and `5e-324`
  where ext/json emits `1.0e+17`, `1.0e+22`, `1.0e-5`, `1.0e-7`, and
  `5.0e-324` at the default `serialize_precision=-1`. Not targeted;
  documented in `tests/upstream-json/.skiplist`.
- With `JSON_UNESCAPED_UNICODE`, fastjson emits U+2028 / U+2029 line
  separators as raw UTF-8. ext/json escapes them unless
  `JSON_UNESCAPED_LINE_TERMINATORS` is also set. Without
  `JSON_UNESCAPED_UNICODE`, both extensions escape them.

[Unreleased]: https://github.com/iliaal/fastjson/compare/0.12.0...HEAD
[0.12.0]: https://github.com/iliaal/fastjson/releases/tag/0.12.0
[0.11.0]: https://github.com/iliaal/fastjson/releases/tag/0.11.0
[0.10.2]: https://github.com/iliaal/fastjson/releases/tag/0.10.2
[0.10.1]: https://github.com/iliaal/fastjson/releases/tag/0.10.1
[0.10.0]: https://github.com/iliaal/fastjson/releases/tag/0.10.0
[0.9.0]: https://github.com/iliaal/fastjson/releases/tag/0.9.0
[0.8.0]: https://github.com/iliaal/fastjson/releases/tag/0.8.0
[0.7.0]: https://github.com/iliaal/fastjson/releases/tag/0.7.0
[0.6.0]: https://github.com/iliaal/fastjson/releases/tag/0.6.0
[0.5.0]: https://github.com/iliaal/fastjson/releases/tag/0.5.0
[0.4.0]: https://github.com/iliaal/fastjson/releases/tag/0.4.0
[0.3.0]: https://github.com/iliaal/fastjson/releases/tag/0.3.0
[0.2.1]: https://github.com/iliaal/fastjson/releases/tag/0.2.1
[0.2.0]: https://github.com/iliaal/fastjson/releases/tag/0.2.0
[0.1.0]: https://github.com/iliaal/fastjson/releases/tag/0.1.0
