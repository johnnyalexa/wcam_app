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
assert_contains "$output" "--input set <INDEX>" "--help"

output="$("$app" --input get)"
assert_contains "$output" "Available camera inputs:" "--input get"

if [[ "$output" == *"No camera input sources found."* ]]; then
    assert_contains "$output" "check camera access permissions" \
        "--input get without accessible sources"
    if output="$("$app" --input set 1 2>&1)"; then
        fail "--input set succeeded without available sources"
    else
        status=$?
    fi
    [[ "$status" -eq 2 ]] || fail "empty input list returned status $status"
    assert_contains "$output" "No camera input sources were found" \
        "--input set without available sources"

    if output="$("$app" 2>&1)"; then
        fail "no-argument preview succeeded without available sources"
    else
        status=$?
    fi
    [[ "$status" -eq 2 ]] || fail "empty default preview returned status $status"
    assert_contains "$output" "No camera input sources were found" \
        "no-argument preview without available sources"
else
    assert_contains "$output" "  1: " "--input get"
    source_count=$(grep -cE '^  [0-9]+: ' <<<"$output")

    invalid_index=$((source_count + 1))
    if output="$("$app" --input set "$invalid_index" 2>&1)"; then
        fail "out-of-range input index was accepted"
    else
        status=$?
    fi
    [[ "$status" -eq 2 ]] || fail "out-of-range input index returned status $status"
    assert_contains "$output" "is not in the current camera list" \
        "out-of-range input index"
fi

if output="$("$app" --input set not-a-number 2>&1)"; then
    fail "non-numeric input index was accepted"
else
    status=$?
fi
[[ "$status" -eq 2 ]] || fail "invalid input index returned status $status"
assert_contains "$output" "Input index must be a positive number" \
    "invalid input index"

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
