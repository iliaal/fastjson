#!/usr/bin/env bash
# Use a disposable fixture for the metadata check's wrapper source lists.
set -Eeuo pipefail

script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
cd "$work"
upstream=tests/upstream-json
mkdir -p "$upstream" vendor/yyjson/patches
revision=0123456789abcdef0123456789abcdef01234567
printf '%s\n' "$revision" > "$upstream/.source-revision"
printf '%s\n' sample.phpt > "$upstream/.manifest"
touch "$upstream/sample.phpt" "$upstream/.skiplist" fastjson.stub.php
printf '| Source php-src commit | %s |\n' "$revision" > "$upstream/README.md"
printf '%s\n' '| Synced count       | 1 |' '| Skipped            | 0 (per .skiplist) |' >> "$upstream/README.md"
printf '%s\n' '| Total upstream tests | 1 |' '| Skipped (categorized) | 0 |' '| Rewritten + run | 1 |' > "$upstream/STATE.md"
printf '%s\n' '## P-001: Example patch' > vendor/yyjson/PATCHES.md
printf '%s\n' '0001-example.patch' > vendor/yyjson/patches/series
printf '%s\n' '- 1-test compat harness' 'with local patches P-001 through P-001.' > README.md
hash=$(sha1sum fastjson.stub.php)
printf ' * Stub hash: %s */\n' "${hash%% *}" > fastjson_arginfo.h

write_lists() {
    printf 'WRAPPER_SOURCES="%s"\nYYJSON_SOURCES="$YYJSON_SRC_DIR/yyjson.c"\n' "$1" > config.m4
    printf 'var wrapper_sources = "%s";\nADD_SOURCES("vendor/yyjson", "yyjson.c", "fastjson");\n' "$2" > config.w32
}

check_rejected() {
    expected=$1
    if bash "$script_dir/check-project-metadata.sh" > output 2>&1; then
        printf 'Expected metadata rejection: %s\n' "$expected" >&2
        cat output >&2
        exit 1
    fi
    grep -Fqx "$expected" output || { cat output >&2; exit 1; }
}

write_lists fastjson.c fastjson.c
bash "$script_dir/check-project-metadata.sh" > output
grep -Fq 'source manifests match' output
write_lists fastjson.c fastjson_decode.c
check_rejected 'config.m4 and config.w32 wrapper source manifests differ'
write_lists '' fastjson.c
check_rejected 'Missing wrapper sources: config.m4=0, config.w32=1'
write_lists fastjson.c ''
check_rejected 'Missing wrapper sources: config.m4=1, config.w32=0'
write_lists '' ''
check_rejected 'Missing wrapper sources: config.m4=0, config.w32=0'
printf '%s\n' 'wrapper source-list regressions passed'
