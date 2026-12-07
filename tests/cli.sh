#!/usr/bin/env bash
set -euo pipefail

app=${1:?Expected the path to the wcam_app executable}

fail()
{
    printf 'FAIL: %s\n' "$1" >&2
    exit 1
}

assert_contains()
{
    local output=$1
    local expected=$2
    local description=$3

    [[ "$output" == *"$expected"* ]] || fail "$description: missing '$expected'"
}

output="$("$app" --help)"
assert_contains "$output" "Usage: wcam_app" "--help"

output="$("$app" --resolution get)"
assert_contains "$output" "320x240" "--resolution get"
assert_contains "$output" "640x480" "--resolution get"

output="$("$app" --resolution set 640x480)"
assert_contains "$output" "Would request camera resolution 640x480" \
    "--resolution set 640x480"

output="$("$app" --resolution set 320X240)"
assert_contains "$output" "Would request camera resolution 320x240" \
    "uppercase resolution separator"

if output="$("$app" --resolution set 800x600 2>&1)"; then
    fail "unsupported resolution was accepted"
else
    status=$?
fi

[[ "$status" -eq 2 ]] || fail "unsupported resolution returned status $status"
assert_contains "$output" "Unsupported resolution '800x600'" \
    "unsupported resolution error"

printf 'CLI tests passed.\n'
