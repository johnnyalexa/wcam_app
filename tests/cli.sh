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

input_output="$("$app" --input get)"
assert_contains "$input_output" "Available camera inputs:" "--input get"

if [[ "$input_output" == *"No camera input sources found."* ]]; then
    assert_contains "$input_output" "check camera access permissions" \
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

    if output="$("$app" --resolution get 2>&1)"; then
        fail "--resolution get succeeded without available sources"
    else
        status=$?
    fi
    [[ "$status" -eq 2 ]] || fail "resolution query without sources returned status $status"
    assert_contains "$output" "cannot query supported resolutions" \
        "--resolution get without available sources"

    if output="$("$app" --resolution set 320x240 2>&1)"; then
        fail "resolution set succeeded without an available camera"
    else
        status=$?
    fi
    [[ "$status" -eq 2 ]] || fail "resolution set without sources returned status $status"
    assert_contains "$output" "No camera input sources were found" \
        "resolution set without available sources"
else
    assert_contains "$input_output" "  1: " "--input get"
    source_count=$(grep -cE '^  [0-9]+: ' <<<"$input_output")

    invalid_index=$((source_count + 1))
    if output="$("$app" --input set "$invalid_index" 2>&1)"; then
        fail "out-of-range input index was accepted"
    else
        status=$?
    fi
    [[ "$status" -eq 2 ]] || fail "out-of-range input index returned status $status"
    assert_contains "$output" "is not in the current camera list" \
        "out-of-range input index"

    resolution_output="$("$app" --resolution get)"
    assert_contains "$resolution_output" "Supported camera resolutions for" \
        "--resolution get"
fi

if output="$("$app" --input set not-a-number 2>&1)"; then
    fail "non-numeric input index was accepted"
else
    status=$?
fi
[[ "$status" -eq 2 ]] || fail "invalid input index returned status $status"
assert_contains "$output" "Input index must be a positive number" \
    "invalid input index"

if output="$("$app" --resolution set 320X240 --invert 2>&1)"; then
    fail "resolution set with an action-only option was accepted"
else
    status=$?
fi
[[ "$status" -eq 2 ]] || fail "mixed resolution/action options returned status $status"
assert_contains "$output" "cannot be combined with action-only options" \
    "valid uppercase resolution parsing"

if output="$("$app" --resolution set 800x600 --invert 2>&1)"; then
    fail "resolution set was not routed to preview mode"
else
    status=$?
fi
[[ "$status" -eq 2 ]] || fail "resolution set with an action returned status $status"
assert_contains "$output" "cannot be combined with action-only options" \
    "arbitrary positive resolution parsing"

if output="$("$app" --resolution set 0x600 2>&1)"; then
    fail "zero-width resolution was accepted"
else
    status=$?
fi
[[ "$status" -eq 2 ]] || fail "invalid dimensions returned status $status"
assert_contains "$output" "Invalid resolution '0x600'" \
    "invalid resolution dimensions"

printf 'CLI tests passed.\n'
