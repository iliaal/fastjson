--TEST--
fastjson_pointer_set: array index validation matches RFC 6901 / pointer_get (no leading zeros, no overflow)
--EXTENSIONS--
fastjson
--FILE--
<?php
/* The splice writer's index parser must agree with yyjson's ptr parser
 * used by pointer_get/_exists: a lone "0" is valid, but leading zeros
 * ("01"), overflowing digit runs, and the "-" append token do not
 * resolve to a settable array location. Otherwise exists() and set()
 * would disagree on the same pointer. */
$doc = '{"arr":[10,20,30]}';

// The 19-digit run fits the length cap but overflows a 32-bit size_t; the
// accumulator's overflow guard keeps set()/get() agreeing (out of range,
// not a wrapped slot) on both word sizes.
foreach (['/arr/0', '/arr/1', '/arr/2', '/arr/01', '/arr/00', '/arr/-',
          '/arr/99999999999999999999999999', '/arr/9999999999999999999',
          '/arr/3'] as $ptr) {
    $get = fastjson_pointer_get($doc, $ptr);
    $set = fastjson_pointer_set($doc, $ptr, 99);
    printf("%-32s get=%-5s set=%s\n", $ptr,
        $get === null ? "null" : json_encode($get),
        $set === false ? "false" : $set);
}

// Forward guards: arrays are not extended as a parent mid-path either. No
// single-check mutation turns these red: the walk's index check, its
// non-container check and the writer's index check each cover the other,
// and "-" is rejected by the same segment parser as the final /arr/- above.
foreach (['/arr/3/x', '/arr/-/x'] as $ptr) {
    $set = fastjson_pointer_set($doc, $ptr, 99);
    printf("%-9s set=%s\n", $ptr, $set === false ? "false" : $set);
}
?>
--EXPECT--
/arr/0                           get=10    set={"arr":[99,20,30]}
/arr/1                           get=20    set={"arr":[10,99,30]}
/arr/2                           get=30    set={"arr":[10,20,99]}
/arr/01                          get=null  set=false
/arr/00                          get=null  set=false
/arr/-                           get=null  set=false
/arr/99999999999999999999999999  get=null  set=false
/arr/9999999999999999999         get=null  set=false
/arr/3                           get=null  set=false
/arr/3/x  set=false
/arr/-/x  set=false
