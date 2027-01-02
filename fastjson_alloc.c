/*
  +----------------------------------------------------------------------+
  | Copyright (c) 2026, Ilia Alshanetsky                                 |
  | Copyright (c) 2026, Advanced Internet Designs Inc.                   |
  +----------------------------------------------------------------------+
  | This source file is subject to the BSD 3-Clause license that is      |
  | bundled with this package in the file LICENSE.                       |
  +----------------------------------------------------------------------+
  | Author: Ilia Alshanetsky <ilia@ilia.ws>                              |
  +----------------------------------------------------------------------+
*/

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include "php.h"
#include "fastjson_alloc.h"

/* yyjson grows its value pool by doubling, so a single infallible request
 * can jump from under memory_limit to past the hard limit, where the engine
 * ends the process. Where the engine queues memory-limit errors, a fallible
 * request that crosses memory_limit queues the error and returns NULL
 * instead, and yyjson fails the read or build. */
static void *fastjson_alc_malloc(void *ctx, size_t size)
{
    (void)ctx;
#ifdef ZEND_HAS_OOM
    return femalloc(size, true);
#else
    return emalloc(size);
#endif
}

static void *fastjson_alc_realloc(void *ctx, void *ptr, size_t old_size, size_t size)
{
    /* yyjson routes NULL pointers and zero sizes to malloc/free itself. */
    (void)ctx;
    (void)old_size;
#ifdef ZEND_HAS_OOM
    return ferealloc(ptr, size, true);
#else
    return erealloc(ptr, size);
#endif
}

static void fastjson_alc_free(void *ctx, void *ptr)
{
    (void)ctx;
    efree(ptr);
}

const yyjson_alc fastjson_php_alc = {
    fastjson_alc_malloc,
    fastjson_alc_realloc,
    fastjson_alc_free,
    NULL
};

static bool fastjson_small_alc_owns(const fastjson_small_alc *s, const void *ptr)
{
    uintptr_t p = (uintptr_t)ptr;
    uintptr_t lo = (uintptr_t)s->bytes;
    uintptr_t hi = lo + FASTJSON_SMALL_ALC_BUF_SIZE;
    return p >= lo && p < hi;
}

static void *fastjson_small_alc_malloc(void *ctx, size_t size)
{
    fastjson_small_alc *s = (fastjson_small_alc *)ctx;
    /* Reserve at least 16 bytes for size == 0 so a request at used == BUF_SIZE
     * never returns the one-past-end pointer `hi` (outside fastjson_small_alc_owns). */
    size_t req = UNEXPECTED(size == 0) ? 1u : size;
    size_t aligned = (req + 15u) & ~(size_t)15u;
    if (EXPECTED(aligned >= req
            && aligned <= FASTJSON_SMALL_ALC_BUF_SIZE - s->used)) {
        void *ptr = s->bytes + s->used;
        s->used += aligned;
        return ptr;
    }
    return fastjson_alc_malloc(NULL, size);
}

static void *fastjson_small_alc_realloc(void *ctx, void *ptr,
                                        size_t old_size, size_t size)
{
    fastjson_small_alc *s = (fastjson_small_alc *)ctx;
    if (fastjson_small_alc_owns(s, ptr)) {
        void *next = fastjson_alc_malloc(NULL, size);
        if (UNEXPECTED(next == NULL)) {
            return NULL;
        }
        size_t copy = old_size < size ? old_size : size;
        if (copy > 0) {
            memcpy(next, ptr, copy);
        }
        return next;
    }
    return fastjson_alc_realloc(NULL, ptr, old_size, size);
}

static void fastjson_small_alc_free(void *ctx, void *ptr)
{
    fastjson_small_alc *s = (fastjson_small_alc *)ctx;
    if (fastjson_small_alc_owns(s, ptr)) {
        return;
    }
    efree(ptr);
}

void fastjson_small_alc_init(fastjson_small_alc *s)
{
    s->alc.malloc = fastjson_small_alc_malloc;
    s->alc.realloc = fastjson_small_alc_realloc;
    s->alc.free = fastjson_small_alc_free;
    s->alc.ctx = s;
    s->used = 0;
}

/* Trim finished output held in a block over 2 MiB to need bytes. The engine
 * cuts such a block in place as long as it stays over 2 MiB. Below that it
 * copies the result into a run of pages while still holding the old block,
 * and the run may take a new 2 MiB chunk. Move only results of 128 KiB or
 * less, whose copy is cheap, and only when a new chunk would fit under the
 * current memory_limit, which may have been lowered since the peak, and under
 * the peaks already reached, so no peak rises and no limit that was met fails.
 * Otherwise cut the block to the smallest size the engine keeps in place,
 * which Windows cannot do. */
zend_string *fastjson_trim_huge_output(zend_string *s, size_t need)
{
    if (!is_zend_mm()) {
        return (zend_string *) erealloc(s, need);
    }
    size_t real = zend_memory_usage(true);
    size_t limit = (size_t) PG(memory_limit);
    bool move = need <= ((size_t)128 << 10)
        && real <= limit && limit - real >= ZEND_MM_CHUNK_SIZE
        && zend_memory_usage(false) + need + ZEND_MM_OVERHEAD
            <= zend_memory_peak_usage(false)
        && real + ZEND_MM_CHUNK_SIZE <= zend_memory_peak_usage(true);
    if (move) {
        /* Copy by hand: erealloc() here would count a debug build's block
         * header twice and take a second page. */
        zend_string *out = (zend_string *) emalloc(need);
        memcpy(out, s, _ZSTR_STRUCT_SIZE(ZSTR_LEN(s)));
        efree(s);
        return out;
    }
#ifdef ZEND_WIN32
    /* Windows cannot cut a block in place, so any other trim would copy. */
    return s;
#else
    return (zend_string *) erealloc(s, MAX(need, ZEND_MM_MAX_LARGE_SIZE + 1));
#endif
}

/* Bytes to ask smart_str for when an output buffer that exists must grow by
 * add bytes past its length. A smart_str grows by 4 KiB pages, and past 2 MiB
 * the engine remaps the block each time, so take up to FASTJSON_OUTPUT_STEP
 * more there; finished output gives back what it does not use. Such blocks
 * start on a 2 MiB boundary, so the next block usually stops them at one.
 * Extend up to a boundary but not across it: the growth that crosses it is the
 * one that may have to copy, and it stays as small as before. Something else
 * can still be mapped in the way, and the engine then copies too, so
 * memory_limit must have room for that. Windows already rounds these blocks up
 * to 2 MiB. */
size_t fastjson_output_step(const smart_str *buf, size_t add)
{
#ifndef ZEND_WIN32
    size_t used = ZSTR_LEN(buf->s);
    size_t held = _ZSTR_STRUCT_SIZE(buf->a) + ZEND_MM_OVERHEAD;
    size_t need = _ZSTR_STRUCT_SIZE(used + add) + ZEND_MM_OVERHEAD;
    size_t end = ZEND_MM_ALIGNED_SIZE_EX(held, ZEND_MM_CHUNK_SIZE);
    if (held > ZEND_MM_CHUNK_SIZE && need < end && is_zend_mm()) {
        size_t size = MIN(end, ZEND_MM_ALIGNED_SIZE_EX(need, ZEND_MM_PAGE_SIZE)
                               + FASTJSON_OUTPUT_STEP);
        size_t real = zend_memory_usage(true);
        size_t limit = (size_t) PG(memory_limit);
        if (real <= limit && limit - real >= size) {
            return size - _ZSTR_STRUCT_SIZE(used) - ZEND_MM_OVERHEAD;
        }
    }
#endif
    return add;
}

void fastjson_output_grow(smart_str *buf, size_t add)
{
    smart_str_alloc(buf, fastjson_output_step(buf, add), 0);
}
