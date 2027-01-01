/*
 * Harness for tests/encode_escape_tail_bounds.phpt, which puts the shipped
 * FASTJSON_STRING_REST_SIZE, fj_load_short(), fastjson_write_ascii_escapes(),
 * fastjson_write_large_json_string() and the shared pre-copied tail writer
 * into the LIFTED_* places below. A small ZSTR_MAX_LEN and static buffers
 * stand in for a buffer near the real
 * limit, which is too large for a test to allocate.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#if defined(__SSE2__)
# include <emmintrin.h>
#endif

#define zend_always_inline inline
#define EXPECTED(x) (x)
#define UNEXPECTED(x) (x)
#define zend_ulong_ntz(x) __builtin_ctzll(x)
typedef unsigned long long zend_ulong;
typedef long zend_long;
typedef uint32_t yyjson_write_flag;
#define YYJSON_WRITE_ESCAPE_SLASHES 1u

#define ZSTR_MAX_LEN ((size_t)4096)
#define FASTJSON_EXACT_NONASCII_THRESHOLD 512
#define FASTJSON_STRING_CHUNK 16
#define FASTJSON_ENCODE_HEX_MASK 1
typedef struct { size_t len; char val[3 * 4096]; } zend_string;
typedef struct { zend_string *s; size_t a; } smart_str;
#define ZSTR_LEN(str) ((str)->len)
#define ZSTR_VAL(str) ((str)->val)
typedef enum {
    FJ_STRING_SIZE_OK, FJ_STRING_SIZE_INVALID_UTF8, FJ_STRING_SIZE_TOO_LARGE,
    FJ_STRING_SIZE_OOM
} fj_string_size_status;

LIFTED_SIZE_MACRO

static int checks, failures;

static void expect(int cond, const char *what, size_t a, size_t b, size_t c)
{
    checks++;
    if (!cond && failures++ < 5) {
        printf("FAIL: %s (%lu, %lu, %lu)\n", what, (unsigned long)a,
               (unsigned long)b, (unsigned long)c);
    }
}

/* Model capacity, failed reserves and expanding escaped bytes. Actual
 * UTF-8/escape output is covered by the PHPTs using the extension. */
static size_t largest_total;
static bool tail_invalid;
static int fail_reserve_at;
static bool expand_chunks;
static int reserve_calls;
static int hex_calls;

static bool fastjson_string_reserve(smart_str *buf, size_t add)
{
    reserve_calls++;
    if (reserve_calls == fail_reserve_at) return false;
    size_t total = ZSTR_LEN(buf->s) + add;
    buf->a = total + 1;
    if (total > largest_total) largest_total = total;
    return true;
}

static bool fastjson_string_is_copyable_ascii(const char *s, size_t len,
    yyjson_write_flag flags, size_t *prefix_len)
{
    (void)flags;
    const char *quote = memchr(s, '"', len);
    *prefix_len = quote ? (size_t)(quote - s) : len;
    return quote == NULL;
}

static char *fastjson_write_string_rest(char *cur, const char *s, size_t len,
                                        yyjson_write_flag flags)
{
    (void)s; (void)flags;
    return tail_invalid ? NULL : cur + (expand_chunks ? len * 6 + 1 : 1);
}

static size_t fastjson_json_chunk_len(const char *s, size_t len, size_t pos,
                                     size_t want)
{
    (void)s;
    return want < len - pos ? want : len - pos;
}

static char *fastjson_write_hex_string_to_buf(char *at, const char *s,
    size_t len, yyjson_write_flag flags, zend_long php_flags)
{
    (void)php_flags;
    return fastjson_write_string_rest(at + 1, s, len, flags);
}

LIFTED_CHUNK_WRITER

LIFTED_HEX_WRITER

static size_t fastjson_copy_clean_ascii(char *dst, const char *s, size_t len,
                                        bool escape_slashes)
{
    (void)escape_slashes;
    const char *quote = memchr(s, '"', len);
    size_t n = quote ? (size_t)(quote - s) : len;
    memcpy(dst, s, n);
    return n;
}

static fj_string_size_status fastjson_json_string_size_from(const char *s,
    size_t len, size_t prefix_len, yyjson_write_flag flags, size_t *out_len)
{
    (void)s; (void)prefix_len; (void)flags;
    *out_len = len * 2 + 2;
    return FJ_STRING_SIZE_OK;
}

static char *yyjson_write_string_to_buf(char *buf, const char *s, size_t len,
                                        yyjson_write_flag flags)
{
    (void)s; (void)len; (void)flags;
    return buf;
}

static char *fastjson_continue_string(char *cur, const char *s, size_t len,
                                      yyjson_write_flag flags)
{
    return yyjson_write_string_to_buf(cur - 1, s, len, flags) + 1;
}

/* The lifted shared helper dispatches HEX tails through the existing
 * writer; the simulated outcome checks its contract without allocating
 * a real near-limit PHP string. Actual escaping is covered by PHPTs. */
static bool fastjson_hex_tail_needed(const char *s, size_t len, zend_long flags)
{
    (void)s; (void)len;
    return flags != 0;
}

static fj_string_size_status fastjson_write_hex_json_string_tail(
    smart_str *buf, const char *s, size_t len, size_t pos, size_t start_pos,
    yyjson_write_flag flags, zend_long php_flags)
{
    (void)s; (void)len; (void)flags; (void)php_flags;
    hex_calls++;
    ZSTR_LEN(buf->s) = tail_invalid ? start_pos : start_pos + 1 + pos + 1;
    return tail_invalid ? FJ_STRING_SIZE_INVALID_UTF8 : FJ_STRING_SIZE_OK;
}

LIFTED_TAIL_WRITER

LIFTED_LARGE_WRITER

/* The reserve for a string with a clean prefix is refused exactly when it
 * goes past ZSTR_MAX_LEN. The bytes already in the buffer go from two below
 * that point up to where the string would not fit even without escapes. */
static void check_reserve_limit(void)
{
    static const size_t lens[] = { 8, 9, 15, 16, 17, 64, 136, 300 };
    static zend_string str;
    static char s[300];
    for (size_t l = 0; l < sizeof(lens) / sizeof(lens[0]); l++) {
        size_t len = lens[l];
        for (size_t tail = 1; tail <= len / 8; tail++) {
            size_t reserve = len - tail + 1 + FASTJSON_STRING_REST_SIZE(tail);
            memset(s, 'a', len - tail);
            memset(s + len - tail, '"', tail);
            for (size_t used = ZSTR_MAX_LEN - reserve - 2;
                    used <= ZSTR_MAX_LEN - len; used++) {
                smart_str buf = { &str, 0 };
                str.len = used;
                largest_total = 0;
                fj_string_size_status status =
                    fastjson_write_large_json_string(&buf, s, len, 0);
                bool fits = used + reserve <= ZSTR_MAX_LEN;
                expect(status == (fits ? FJ_STRING_SIZE_OK
                                       : FJ_STRING_SIZE_TOO_LARGE),
                       "status for length, tail, used", len, tail, used);
                expect(largest_total == (fits ? used + reserve : 0),
                       "reserve for length, tail, used", len, tail, used);
            }
        }
    }
}

/* The direct writer and pointer splicer share this status/rollback path.
 * Exercise both length guards independently, the exact fitting reserve,
 * malformed-tail rollback, and dispatch to the HEX writer. */
static void check_shared_tail(void)
{
    static zend_string str;
    static char s[1000];
    memset(s, 'a', sizeof(s));
    const size_t pos = 5;
    for (size_t tail = 1; tail <= 700; tail++) {
        size_t reserve = FASTJSON_STRING_REST_SIZE(tail);
        size_t len = pos + tail;
        for (int delta = -1; delta <= 1; delta++) {
            size_t used = reserve + pos + 2 <= ZSTR_MAX_LEN
                ? ZSTR_MAX_LEN - reserve - pos - 1 + delta : 0;
            smart_str buf = { &str, 0 };
            str.len = used;
            largest_total = 0;
            size_t prefix_end = used + 1 + pos;
            bool fits = reserve <= ZSTR_MAX_LEN - prefix_end;
            fj_string_size_status status = fastjson_write_escaped_string_tail(
                &buf, s, len, pos, used, 0, 0);
            expect(status == (fits ? FJ_STRING_SIZE_OK : FJ_STRING_SIZE_TOO_LARGE),
                   "shared tail status", tail, used, delta + 1);
            expect(largest_total == (fits ? prefix_end + reserve : 0),
                   "shared tail reserve", tail, used, delta + 1);
            expect(str.len == (fits ? prefix_end + 1 : used),
                   "shared tail length", tail, used, delta + 1);
        }
    }
    /* Removing the multiplication guard would let a size_t wrap pass the
     * remaining-capacity check. The simulated writer never reads this input. */
    {
        smart_str buf = { &str, 0 };
        str.len = 20;
        largest_total = 0;
        fj_string_size_status status = fastjson_write_escaped_string_tail(
            &buf, s, SIZE_MAX / 6 + 3, 1, 20, 0, 0);
        expect(status == FJ_STRING_SIZE_TOO_LARGE && largest_total == 0
                   && str.len == 20, "shared tail multiply overflow", 0, 0, 0);
    }
    for (int hex = 0; hex <= 1; hex++) {
        for (int invalid = 0; invalid <= 1; invalid++) {
            smart_str buf = { &str, 0 };
            size_t used = 20;
            str.len = used;
            tail_invalid = invalid != 0;
            hex_calls = 0;
            fj_string_size_status status = fastjson_write_escaped_string_tail(
                &buf, s, 20, pos, used, 0, hex);
            expect(status == (invalid ? FJ_STRING_SIZE_INVALID_UTF8 : FJ_STRING_SIZE_OK),
                   "shared tail error policy", hex, invalid, 0);
            expect(str.len == (invalid ? used : used + pos + 2),
                   "shared tail rollback", hex, invalid, str.len);
            expect(hex_calls == hex, "shared HEX dispatch", hex, invalid, hex_calls);
        }
    }
    tail_invalid = false;
}

static void check_failed_reserve(void)
{
    static zend_string str;
    char s[64];
    memset(s, 'a', sizeof(s));
    fail_reserve_at = 1;
    for (int variant = 0; variant < 3; variant++) {
        smart_str buf = { &str, 0 };
        str.len = 20;
        reserve_calls = 0;
        largest_total = 0;
        memset(str.val, 0x5a, sizeof(str.val));
        fj_string_size_status status;
        if (variant == 2) {
            status = fastjson_write_escaped_string_tail(
                &buf, s, sizeof(s), 5, 20, 0, 0);
        } else {
            s[sizeof(s) - 1] = variant == 0 ? 'a' : '"';
            status = fastjson_write_large_json_string(&buf, s, sizeof(s), 0);
        }
        expect(status == FJ_STRING_SIZE_OOM && reserve_calls == 1
                   && str.len == 20 && str.val[20] == 0x5a,
               "failed reserve stops before write", variant, reserve_calls, str.len);
    }
    /* Fail the first/second allocation in the chunked and exact-size
     * writers, and the small HEX reserve. Assert the failure is reached,
     * the length rolls back, and no subsequent reserve is attempted. */
    char big[512];
    memset(big, '"', sizeof(big));
    expand_chunks = true;
    for (int variant = 0; variant < 5; variant++) {
        smart_str buf = { &str, 0 };
        str.len = 20;
        reserve_calls = 0;
        fail_reserve_at = (variant == 1 || variant == 3) ? 2 : 1;
        fj_string_size_status status;
        if (variant < 2) {
            status = fastjson_write_json_string_chunked(&buf, big, 128, 0, 0);
        } else if (variant < 4) {
            status = fastjson_write_large_json_string(&buf, big, sizeof(big), 0);
        } else {
            status = fastjson_write_hex_json_string(&buf, big, 8, 0, 1);
        }
        expect(status == FJ_STRING_SIZE_OOM && reserve_calls == fail_reserve_at
                   && str.len == 20,
               "failed chunk/exact/HEX reserve", variant, reserve_calls, str.len);
    }
    expand_chunks = false;
    fail_reserve_at = 0;
}

#if defined(__SSE2__)
char *fastjson_write_ascii_escapes(char *cur, const char *s, size_t len,
    yyjson_write_flag flags) __attribute__((noinline));

LIFTED_ESCAPE_WRITER

static __attribute__((noinline)) void fill_stack(unsigned char byte)
{
    volatile unsigned char stack[1024];
    for (size_t i = 0; i < sizeof(stack); i++) stack[i] = byte;
}

/* The writer stores whole blocks, so bytes land after the string's end. They
 * must not depend on what the stack held, and must stay in the reserve. */
static void check_spare_bytes(void)
{
    static const char units[][3] = { "\"", "\x01", "a\"", "\x01" "a" };
    static char s[100], out[2][1024];
    for (size_t u = 0; u < sizeof(units) / sizeof(units[0]); u++) {
        size_t unit = strlen(units[u]);
        for (size_t len = 1; len <= sizeof(s); len++) {
            for (size_t i = 0; i < len; i++) s[i] = units[u][i % unit];
            for (int run = 0; run < 2; run++) {
                memset(out[run], 0xEE, sizeof(out[run]));
                fill_stack(run ? 0x55 : 0xAA);
                fastjson_write_ascii_escapes(out[run], s, len, 0);
            }
            expect(memcmp(out[0], out[1], sizeof(out[0])) == 0,
                   "stack bytes after the string for unit, length", u, len, 0);
            size_t end = sizeof(out[0]);
            while (end > 0 && (unsigned char)out[0][end - 1] == 0xEE) end--;
            expect(end <= FASTJSON_STRING_REST_SIZE(len),
                   "write past the reserve for unit, length, end", u, len, end);
        }
    }
}
#endif

int main(void)
{
    check_reserve_limit();
    check_shared_tail();
    check_failed_reserve();
#if defined(__SSE2__)
    check_spare_bytes();
#endif
    printf("%d checks, %d failures\n", checks, failures);
    return failures != 0;
}
