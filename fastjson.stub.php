<?php

/**
 * @generate-class-entries
 * @generate-legacy-arginfo 80100
 */

/**
 * @var int
 * @cvalue FASTJSON_ERROR_NONE
 */
const FASTJSON_ERROR_NONE = UNKNOWN;

/**
 * @var int
 * @cvalue FASTJSON_ERROR_DEPTH
 */
const FASTJSON_ERROR_DEPTH = UNKNOWN;

/**
 * @var int
 * @cvalue FASTJSON_ERROR_STATE_MISMATCH
 */
const FASTJSON_ERROR_STATE_MISMATCH = UNKNOWN;

/**
 * @var int
 * @cvalue FASTJSON_ERROR_CTRL_CHAR
 */
const FASTJSON_ERROR_CTRL_CHAR = UNKNOWN;

/**
 * @var int
 * @cvalue FASTJSON_ERROR_SYNTAX
 */
const FASTJSON_ERROR_SYNTAX = UNKNOWN;

/**
 * @var int
 * @cvalue FASTJSON_ERROR_UTF8
 */
const FASTJSON_ERROR_UTF8 = UNKNOWN;

/**
 * @var int
 * @cvalue FASTJSON_ERROR_RECURSION
 */
const FASTJSON_ERROR_RECURSION = UNKNOWN;

/**
 * @var int
 * @cvalue FASTJSON_ERROR_INF_OR_NAN
 */
const FASTJSON_ERROR_INF_OR_NAN = UNKNOWN;

/**
 * @var int
 * @cvalue FASTJSON_ERROR_UNSUPPORTED_TYPE
 */
const FASTJSON_ERROR_UNSUPPORTED_TYPE = UNKNOWN;

/**
 * @var int
 * @cvalue FASTJSON_ERROR_INVALID_PROPERTY_NAME
 */
const FASTJSON_ERROR_INVALID_PROPERTY_NAME = UNKNOWN;

/**
 * @var int
 * @cvalue FASTJSON_ERROR_UTF16
 */
const FASTJSON_ERROR_UTF16 = UNKNOWN;

/**
 * @var int
 * @cvalue FASTJSON_ERROR_NON_BACKED_ENUM
 */
const FASTJSON_ERROR_NON_BACKED_ENUM = UNKNOWN;

/**
 * Decode flag (fastjson-only, no ext/json equivalent): tolerate the
 * JSONC subset: line/block comments, trailing commas, leading BOM.
 * @var int
 * @cvalue FASTJSON_DECODE_RELAXED
 */
const FASTJSON_DECODE_RELAXED = UNKNOWN;

/**
 * Returns the fastjson extension version string (matches
 * PHP_FASTJSON_VERSION in php_fastjson.h).
 * @frameless-function {"arity": 0}
 */
function fastjson_version(): string {}

/**
 * Encodes a PHP value to a JSON string.
 *
 * Returns the JSON string on success, or false on failure (with
 * fastjson_last_error() set). The false-on-failure behavior matches
 * ext/json's json_encode().
 *
 * Supported $flags (byte-identical to ext/json on the common path):
 *   JSON_PRETTY_PRINT             - 4-space indented output
 *   JSON_UNESCAPED_SLASHES        - don't escape forward slashes
 *   JSON_UNESCAPED_UNICODE        - emit non-ASCII as raw UTF-8
 *                                   instead of \uXXXX escapes
 *   JSON_FORCE_OBJECT             - encode any array as a JSON object
 *   JSON_HEX_TAG / HEX_AMP /
 *   HEX_APOS / HEX_QUOT           - substitute targeted chars with
 *                                   \u00XX escapes
 *   JSON_NUMERIC_CHECK            - emit numeric-looking strings as
 *                                   JSON numbers
 *   JSON_PRESERVE_ZERO_FRACTION   - keep ".0" on integer-valued
 *                                   doubles (default strips it)
 *   JSON_PARTIAL_OUTPUT_ON_ERROR  - substitute on per-value errors
 *                                   instead of aborting
 *   JSON_INVALID_UTF8_IGNORE      - drop malformed UTF-8 in strings
 *   JSON_INVALID_UTF8_SUBSTITUTE  - replace malformed UTF-8 with U+FFFD
 *   JSON_THROW_ON_ERROR           - throw JsonException on encode
 *                                   failure (instead of returning
 *                                   false); global error state is
 *                                   preserved per ext/json's contract
 *
 * JSON_PARTIAL_OUTPUT_ON_ERROR takes precedence over JSON_THROW_ON_ERROR.
 * With both flags, encoding errors set fastjson_last_error() without
 * throwing JsonException; successful encoding clears the error state.
 *
 * Very large or very small doubles may render in a different but
 * numerically equivalent notation: 1.0e17 encodes as "100000000000000000.0"
 * where json_encode() emits "1.0e+17", and 1.0e-5 as "0.00001" vs
 * "1.0e-5". See CHANGELOG.md for the full divergence list.
 *
 * The $depth parameter limits container nesting. Without
 * JSON_PARTIAL_OUTPUT_ON_ERROR or JSON_THROW_ON_ERROR, depth and recursion
 * errors return false and set fastjson_last_error() to FASTJSON_ERROR_DEPTH
 * or FASTJSON_ERROR_RECURSION, respectively. JSON_THROW_ON_ERROR instead
 * throws JsonException while preserving the previous error state.
 * JSON_PARTIAL_OUTPUT_ON_ERROR takes precedence: it substitutes null for an
 * over-depth subtree or recursive reference and records the error. Unlike
 * ext/json, fastjson truncates over-depth subtrees in partial output.
 *
 * The depth limit is checked when encoding a container, not a scalar.
 * For example, fastjson_encode([], 0, 0) returns false without raising
 * ValueError, while fastjson_encode(42, 0, 0) returns "42". JsonSerializable
 * results and backed enum values use their serialized value's container depth.
 * A $depth outside the int range raises ValueError before anything is
 * encoded, for scalars too, and leaves the recorded error unchanged. This
 * matches the range check json_encode() gained in php-src GH-23589 and
 * applies on every PHP version fastjson supports.
 */
function fastjson_encode(mixed $value, int $flags = 0, int $depth = 512): string|false {}

/**
 * Encodes $value to JSON and writes it to $filename in one call.
 *
 * Encodes before opening the destination. If encoding fails without producing
 * JSON bytes, the helper does not create or truncate the file. This differs
 * from passing a false encode result to file_put_contents(), which writes an
 * empty string. JSON_PARTIAL_OUTPUT_ON_ERROR can produce JSON despite an
 * encoding error; that output is still written. User callbacks may have their
 * own side effects.
 *
 * The file is written through the PHP streams layer, so stream wrappers
 * and open_basedir apply. The write is not atomic. $flags and $depth carry
 * the semantics of fastjson_encode(). Unlike file_put_contents(), this
 * function returns a boolean, not a byte count.
 *
 * Returns true when the produced JSON is successfully written, including
 * partial output. With JSON_PARTIAL_OUTPUT_ON_ERROR, true can be returned
 * while fastjson_last_error() reports the encoding error. Returns false if
 * encoding produces no JSON or file I/O fails; exceptions are described
 * below. On a false return, fastjson_last_error() is set.
 *
 * Fastjson does not ask the streams layer to report open errors, but
 * open_basedir, individual wrappers, and write callbacks may emit their own
 * warnings, as they do under file_put_contents().
 * I/O failures use FASTJSON_ERROR_SYNTAX to stay inside the JSON_ERROR_*
 * code range; use fastjson_last_error_msg() ("Failed to open file for writing" or
 * "Failed to write file") to distinguish them from encode failures.
 * JSON_THROW_ON_ERROR throws on an encode error unless
 * JSON_PARTIAL_OUTPUT_ON_ERROR is also set. A reported I/O failure returns
 * false rather than throwing JsonException. Exceptions from user callbacks
 * or stream wrappers propagate.
 */
function fastjson_file_encode(string $filename, mixed $value, int $flags = 0, int $depth = 512): bool {}

/**
 * Decodes a JSON string into a PHP value.
 *
 * Returns the decoded value (mixed: null, bool, int, float, string,
 * array, or stdClass) on success, or null on parse failure (with
 * fastjson_last_error() set). Null is also a valid decoded value, so
 * check fastjson_last_error() to tell a decoded null from a failure.
 *
 * $associative selects the object representation:
 *   - true:  JSON objects decode to associative arrays.
 *   - false: JSON objects decode to stdClass.
 *   - null (default): pivots on JSON_OBJECT_AS_ARRAY in $flags;
 *     without the bit, JSON objects decode to stdClass.
 *
 * Supported $flags:
 *   JSON_OBJECT_AS_ARRAY          - decode objects as assoc arrays
 *                                   (only honored when $associative
 *                                   is null)
 *   JSON_BIGINT_AS_STRING         - emit integers that overflow PHP
 *                                   int range as strings instead of
 *                                   widening to double
 *   JSON_INVALID_UTF8_IGNORE      - drop malformed UTF-8 in strings
 *   JSON_INVALID_UTF8_SUBSTITUTE  - replace malformed UTF-8 with U+FFFD
 *   JSON_THROW_ON_ERROR           - throw JsonException on parse
 *                                   failure; global error state is
 *                                   preserved per ext/json's contract
 *   FASTJSON_DECODE_RELAXED       - tolerate the JSONC subset
 *                                   (line/block comments, trailing
 *                                   commas, leading BOM) that ext/json
 *                                   rejects; fastjson-only, no JSON_*
 *                                   equivalent
 *
 * The $depth parameter caps recursion while building the PHP result,
 * after yyjson has parsed the full input. It does not limit parser
 * memory or CPU time. Malformed input reports its parse error even if
 * it also exceeds $depth. $depth <= 0 or > INT_MAX raises a ValueError.
 * @frameless-function {"arity": 1}
 * @frameless-function {"arity": 2}
 */
function fastjson_decode(string $json, ?bool $associative = null, int $depth = 512, int $flags = 0): mixed {}

/**
 * Reads $filename and decodes its contents as JSON in one call.
 *
 * The file is read through the PHP streams layer, so stream wrappers
 * (php://, user-registered wrappers) and open_basedir apply. $associative,
 * $depth, and $flags carry the semantics of fastjson_decode(). Invalid
 * $depth arguments are rejected before opening the file. Unlike composing
 * file_get_contents() with fastjson_decode(), I/O failures are reported
 * separately from JSON parse failures, as described below.
 *
 * Returns the decoded value on success, or null on failure, with the same
 * contract as fastjson_decode(): check fastjson_last_error() to tell a
 * decoded null from a failure. Failure covers both an unreadable file and
 * a JSON parse error. Fastjson does not ask
 * the streams layer to report open errors, but open_basedir, individual
 * wrappers, and read callbacks may emit their own warnings, as they do
 * under file_get_contents(). I/O failures use FASTJSON_ERROR_SYNTAX to
 * stay inside the JSON_ERROR_* code range; use fastjson_last_error_msg()
 * ("Failed to open file for reading" or "Failed to read file") to
 * distinguish them from parse errors. JSON_THROW_ON_ERROR throws on a
 * parse error; an I/O failure still returns null (a filesystem error
 * is not a JSON error).
 */
function fastjson_file_decode(string $filename, ?bool $associative = null, int $depth = 512, int $flags = 0): mixed {}

/**
 * Reads a single value from $json at the given RFC 6901 JSON Pointer.
 *
 * Resolves the pointer against the parsed document and decodes only the
 * referenced subtree into a PHP value; the rest of the document is never
 * materialized into PHP. Standard pointer syntax: "/users/0/email";
 * the empty pointer "" selects the whole document.
 *
 * Returns the value at the pointer, or null when the pointer does not
 * resolve. A missing path or a malformed pointer means "no value" and
 * leaves the error state clear. A pointer that resolves to a JSON null also
 * returns null, so the return value alone cannot distinguish a missing path
 * from a present null. Use fastjson_pointer_exists() to check whether the
 * path exists.
 *
 * If an object traversed by the pointer contains the selected member more
 * than once, RFC 6901 evaluation is ambiguous. The function returns null with
 * FASTJSON_ERROR_SYNTAX, or throws under JSON_THROW_ON_ERROR. A pointer
 * carrying $depth or more segments (or above an internal absolute segment
 * cap) fails with FASTJSON_ERROR_DEPTH instead of resolving. JSON parse
 * errors use the same error path. Otherwise $associative, $depth, and $flags
 * (including FASTJSON_DECODE_RELAXED) carry the same semantics as
 * fastjson_decode() and apply to the decoded subtree.
 *
 * With JSON_INVALID_UTF8_IGNORE or JSON_INVALID_UTF8_SUBSTITUTE, member
 * names are matched after the UTF-8 sanitization fastjson_decode() applies
 * (SUBSTITUTE wins when both are set), so the pointer selects the key the
 * decoded result would show. Members whose names become equal after
 * sanitization count as duplicates, so selecting that name is ambiguous.
 * @frameless-function {"arity": 2}
 * @frameless-function {"arity": 3}
 */
function fastjson_pointer_get(string $json, string $pointer, ?bool $associative = null, int $depth = 512, int $flags = 0): mixed {}

/**
 * Reports whether the RFC 6901 JSON Pointer $pointer resolves to a value
 * in $json.
 *
 * Returns true when the pointer resolves, including to a JSON null (unlike
 * fastjson_pointer_get, this tells "present but null" from "absent"), false when the path is missing or the
 * pointer is malformed. Nothing is materialized into PHP.
 *
 * A false return with fastjson_last_error() == FASTJSON_ERROR_NONE means
 * the path is absent. A duplicate selected member is ambiguous and sets
 * FASTJSON_ERROR_SYNTAX; a pointer above the internal absolute segment cap
 * sets FASTJSON_ERROR_DEPTH. JSON parse errors also set an error. Either error
 * throws under JSON_THROW_ON_ERROR. $flags carries the parse-affecting bits of
 * fastjson_decode() (e.g. FASTJSON_DECODE_RELAXED, JSON_THROW_ON_ERROR).
 * JSON_INVALID_UTF8_IGNORE and JSON_INVALID_UTF8_SUBSTITUTE match member
 * names after sanitization and treat names that become equal as duplicates,
 * as fastjson_pointer_get() does.
 * @frameless-function {"arity": 2}
 * @frameless-function {"arity": 3}
 */
function fastjson_pointer_exists(string $json, string $pointer, int $flags = 0): bool {}

/**
 * Sets the value at the RFC 6901 JSON Pointer $pointer in $json to $value
 * and returns the re-serialized JSON document.
 *
 * An immutable splice writer re-emits the parsed document and materializes
 * only $value from PHP, which avoids a full decode/re-encode round-trip for a single edit on a large document. Missing
 * parent objects are created; the empty pointer "" replaces the whole
 * document. Returns false (or throws under JSON_THROW_ON_ERROR) when $json
 * fails to parse, when $value cannot be encoded, or when the pointer cannot
 * resolve to a settable location (e.g. a scalar mid-path, or an array
 * index at or past the end of the array). Arrays are never extended: an
 * index equal to the array's length and the "-" token fail too, so only
 * existing elements can be replaced. If an object on the pointer path
 * contains the target member more than once, the location is ambiguous and
 * the operation fails instead of replacing every duplicate.
 *
 * $depth is argument #4 and bounds nesting in the re-serialized result.
 * The replacement value consumes the budget remaining at its pointer path;
 * an input subtree that is replaced wholesale does not consume output depth.
 * JSON_PRETTY_PRINT, JSON_UNESCAPED_SLASHES,
 * JSON_UNESCAPED_UNICODE, and JSON_HEX_* format the whole output.
 * Value-transforming flags (JSON_NUMERIC_CHECK,
 * JSON_PRESERVE_ZERO_FRACTION, JSON_FORCE_OBJECT,
 * JSON_PARTIAL_OUTPUT_ON_ERROR, and JSON_INVALID_UTF8_IGNORE/SUBSTITUTE)
 * apply to $value only; untouched parsed values retain their JSON types and
 * numeric representation. FASTJSON_DECODE_RELAXED and JSON_THROW_ON_ERROR
 * apply to $json.
 *
 * Untouched number lexemes are preserved exactly. Untouched strings are
 * re-emitted by yyjson's writer, so documented escaping divergences such as
 * U+2028/U+2029 still apply to the whole output, not only the edited node.
 */
function fastjson_pointer_set(string $json, string $pointer, mixed $value, int $depth = 512, int $flags = 0): string|false {}

/**
 * Applies an RFC 7396 JSON Merge Patch ($patch) to $target and returns
 * the merged document as a PHP value.
 *
 * Merge semantics (RFC 7396): objects merge recursively; a non-object
 * patch replaces the target wholesale; a null member deletes the
 * corresponding key from the target. Returns a PHP value rather than a
 * JSON string; pass it to fastjson_encode() for byte-consistent output.
 * RFC 7396 does not define duplicate member handling. Fastjson canonicalizes
 * objects it merges using the last member's value and the first member's
 * insertion position, matching PHP's decoded-object model.
 *
 * On a JSON parse error in either operand, returns null with
 * fastjson_last_error() set (or throws under JSON_THROW_ON_ERROR).
 * $depth bounds the effective merged result: operand subtrees deleted or
 * replaced by the patch need not fit, while every retained subtree must fit.
 * Otherwise $associative and $flags (including FASTJSON_DECODE_RELAXED for
 * the operand parse) carry the same semantics as fastjson_decode().
 * @frameless-function {"arity": 2}
 * @frameless-function {"arity": 3}
 */
function fastjson_merge_patch(string $target, string $patch, ?bool $associative = null, int $depth = 512, int $flags = 0): mixed {}

/**
 * Validates that the given string is well-formed JSON.
 * Returns true on success, false on any parse error.
 *
 * On failure, fastjson_last_error() and fastjson_last_error_msg()
 * carry an ext/json-compatible JSON_ERROR_* code and yyjson's
 * error message. On success, the error state is reset.
 *
 * The $depth parameter caps nesting exactly as in fastjson_decode():
 * inputs nesting $depth or more containers deep fail with
 * FASTJSON_ERROR_DEPTH (a scalar needs depth >= 1, "[]" needs
 * depth >= 2, "[[[1]]]" needs depth >= 4). The parser tracks nesting
 * without building a value tree; the cap is checked only after a
 * successful parse. It does not stop parsing early or bound memory:
 * deep inputs grow a nesting stack, and long numeric tokens at the
 * input tail may need temporary storage. Parse errors take precedence
 * over a nesting-depth error.
 *
 * Argument checks run in this order: unsupported flags raise ValueError;
 * empty input returns false with FASTJSON_ERROR_SYNTAX; otherwise
 * $depth <= 0 or > INT_MAX raises ValueError.
 *
 * The only $flags value accepted is JSON_INVALID_UTF8_IGNORE. Any
 * other bits raise a ValueError, matching ext/json's contract.
 * @frameless-function {"arity": 1}
 * @frameless-function {"arity": 2}
 * @frameless-function {"arity": 3}
 */
function fastjson_validate(string $json, int $depth = 512, int $flags = 0): bool {}

/**
 * Returns the currently recorded fastjson JSON_ERROR_* code in this request,
 * or JSON_ERROR_NONE (0) when no error is recorded. A successful call need
 * not clear a prior error: throw-mode encoding and decoding preserve it,
 * while partial-output encoding can return JSON and record an error.
 * See each operation's flag and error-handling contract.
 * Values and FASTJSON_ERROR_* aliases match ext/json's constants.
 * yyjson does not distinguish every ext/json parse category: raw control
 * characters and invalid UTF-16 surrogate escapes are currently reported as
 * FASTJSON_ERROR_UTF8 rather than CTRL_CHAR or UTF16.
 * @frameless-function {"arity": 0}
 */
function fastjson_last_error(): int {}

/**
 * Returns the human-readable message for the currently recorded fastjson
 * error in this request, or "No error" if no error is recorded. Parse
 * diagnostics from yyjson can be more specific than ext/json's static
 * error strings.
 * @frameless-function {"arity": 0}
 */
function fastjson_last_error_msg(): string {}

/**
 * Returns the byte offset into the input for the currently recorded
 * fastjson parse error, or -1 when no error is recorded or the error has
 * no source position. Only JSON parse errors carry one; other errors, for
 * example encode, file I/O, depth, invalid property name, and JSON Pointer
 * resolution errors (a duplicate selected member, or no settable location
 * in fastjson_pointer_set()), report -1. Preserving a prior error state
 * also preserves its source position.
 *
 * The offset indexes the raw input bytes; pair it with
 * fastjson_last_error_info() for the 1-based line and column.
 * @frameless-function {"arity": 0}
 */
function fastjson_last_error_pos(): int {}

/**
 * Returns the currently recorded fastjson error as a structured array, folding
 * fastjson_last_error(), fastjson_last_error_msg(), and
 * fastjson_last_error_pos() into one call:
 *
 *   [
 *     'code' => int,    // FASTJSON_ERROR_* / JSON_ERROR_* code
 *     'msg'  => string, // "No error" when none
 *     'pos'  => int,    // byte offset, -1 when none/not-applicable
 *     'line' => int,    // 1-based line, 0 when unknown
 *     'col'  => int,    // 1-based column, 0 when unknown
 *   ]
 *
 * Line and column are populated for parse errors that carry a source
 * position; other errors, for example encode, file I/O, depth, invalid
 * property name, and JSON Pointer resolution errors, report pos -1 /
 * line 0 / col 0.
 * @frameless-function {"arity": 0}
 */
function fastjson_last_error_info(): array {}
