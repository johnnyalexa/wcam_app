#!/usr/bin/env bash
set -euo pipefail

app=${1:?Expected the path to the wcam_app executable}
output=""

fail()
{
    printf 'FAIL: %s\n' "$1" >&2
    if [[ -n "$output" ]]; then
        printf '%s\n' "$output" >&2
    fi
    exit 1
}

skip()
{
    printf 'SKIP: %s\n' "$1"
    exit 77
}

assert_contains()
{
    local expected=$1
    [[ "$output" == *"$expected"* ]] || fail "missing '$expected'"
}

assert_count()
{
    local expected=$1
    local expected_count=$2
    local actual_count

    actual_count=$(grep -Fc -- "$expected" <<<"$output" || true)
    [[ "$actual_count" -eq "$expected_count" ]] \
        || fail "expected '$expected' $expected_count times, got $actual_count"
}

send_keys()
{
    local key
    for key in "$@"; do
        printf '%s' "$key"
        sleep 0.25
    done
}

send_repeated_key()
{
    local key=$1
    local count=$2
    local index
    for ((index = 0; index < count; ++index)); do
        printf '%s' "$key"
        sleep 0.12
    done
}

command -v script >/dev/null 2>&1 || skip "util-linux script is required for a PTY"
command -v timeout >/dev/null 2>&1 || skip "timeout is required"
[[ -n "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ]] \
    || skip "a graphical display is required for the camera preview"

inputs=$("$app" --input get 2>&1) || fail "--input get failed"
if [[ "$inputs" == *"No camera input sources found."* ]]; then
    skip "no accessible camera was found"
fi

resolutions=$("$app" --resolution get 2>&1) \
    || fail "--resolution get failed"
grep -Fq '  640x480' <<<"$resolutions" \
    || skip "camera does not advertise 640x480"

printf -v app_command '%q --resolution set 640x480' "$app"
if output=$(
    {
        sleep 2
        send_keys i i
        send_keys v i i
        send_keys h i i
        # Both flips are active; toggle each off before the scale checks.
        send_keys v h
        send_keys i i
        send_repeated_key - 18
        send_keys v h v h v h v h
        send_keys i i
        send_repeated_key + 33
        send_keys v h v h v h v h
        send_keys i i
        send_repeated_key - 20
        send_keys v h v h v h v h
        send_keys i i
        send_keys '?'
        send_keys q
    } | timeout 45s script -qefc "$app_command" /dev/null 2>&1
); then
    :
else
    status=$?
    fail "interactive preview exited with status $status"
fi

assert_contains "at 640x480"
assert_contains "Interactive controls:"
assert_contains "Preview controls:"
assert_contains "(25%; aspect ratio preserved"
assert_contains "Minimum output scale reached (25%)."
assert_contains "(400%; aspect ratio preserved"
assert_contains "Maximum output scale reached (400%)."
assert_count "Minimum output scale reached (25%)." 3
assert_count "Maximum output scale reached (400%)." 3
assert_count "Horizontal flip enabled." 7
assert_count "Both flips enabled (180-degree rotation)." 7
assert_count "Vertical flip enabled." 7
assert_count "Flips disabled." 7
assert_count "Color inversion enabled." 7
assert_count "Color inversion disabled." 7
assert_contains "Stopping preview."
fps_pattern='duration=([1-9][0-9]*\.[0-9]+|0\.[0-9]*[1-9][0-9]*)s, input=[0-9]+\.[0-9]+ FPS \([0-9]*[1-9][0-9]* buffers\), sink=[0-9]+\.[0-9]+ FPS \([0-9]*[1-9][0-9]* buffers\), difference\(sink-input\)=[+-][0-9]+\.[0-9]+ FPS'
fps_intervals=$(sed '/Stopping preview\./,$d' <<<"$output" \
    | grep -oE "FPS interval: $fps_pattern" || true)
[[ -n "$fps_intervals" ]] || fail "missing or invalid periodic FPS report"
interval_count=$(grep -Fc 'FPS interval:' <<<"$output" || true)
valid_interval_count=$(grep -Fc 'FPS interval:' <<<"$fps_intervals" || true)
[[ "$interval_count" -eq "$valid_interval_count" ]] \
    || fail "a periodic FPS report was missing, invalid, or printed after exit"
if ! awk -F 'duration=|s,' '{if ($2 < 10) exit 1}' <<<"$fps_intervals"; then
    fail "periodic FPS report covered less than 10 seconds"
fi
[[ "$output" != *"FPS interval: unavailable"* ]] \
    || fail "unavailable periodic FPS report"
assert_count "FPS final interval:" 1
fps_final_interval=$(grep -oE "FPS final interval: $fps_pattern" <<<"$output" || true)
[[ -n "$fps_final_interval" ]] || fail "missing or invalid final FPS interval"
assert_count "FPS summary:" 1
fps_summary=$(grep -oE "FPS summary: $fps_pattern" <<<"$output" || true)
[[ -n "$fps_summary" ]] || fail "missing or invalid FPS summary"

scale_values=$(grep -oE '\([0-9]+%;' <<<"$output" || true)
[[ -n "$scale_values" ]] || fail "no scaled-image percentages were printed"
while IFS= read -r scale; do
    scale=${scale#(}
    scale=${scale%;}
    scale=${scale%\%}
    if ((scale < 25 || scale > 400)); then
        fail "reported scale $scale% outside the 25%-400% range"
    fi
done <<<"$scale_values"

printf '%s\n%s\n%s\n' "$fps_intervals" "$fps_final_interval" "$fps_summary"
printf 'Interactive control tests passed.\n'
