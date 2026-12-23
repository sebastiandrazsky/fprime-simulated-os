#!/bin/bash
# seeds.sh <first seed> <last seed> <deployment> [arguments ...]
#
# Runs a simulated deployment once with each seed, in an empty directory each time, and prints the runs that failed,
# had no connection at the end or ended with a silent link. The other SIM_* settings come from the environment. JOBS
# runs at a time, 4 by default. A run is stopped after LIMIT seconds of processor time, 60 by default.
# Exits with 1 if a run is printed, and with 2 if the deployment cannot be tested like this.
set -u

absolute() { echo "$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"; }

if [ "${1:-}" = --one ]; then
    directory="$(mktemp -d)" && mkdir "$directory/run" && cd "$directory/run" || exit 255
    limit="${LIMIT:-60}" next=0
    (ulimit -S -t "$limit" && SIM_SEED="$2" exec "${@:3}") > ../out 2>&1
    code=$?
    summary="$(grep '^SIM seed=' ../out)"
    if grep -q '^SIM error' ../out; then
        echo "seed $2: exit code $code, $(grep -m 1 '^SIM error' ../out)"
        next=255 # xargs starts no more runs
    elif [ $code -eq $((128 + $(kill -l XCPU))) ]; then
        echo "seed $2: exit code $code, stopped after $limit s of processor time"
    elif [ $code -ne 0 ] || [ -z "$summary" ] || [[ "$summary" =~ link=(NONE|DOWN|STALLED) ]]; then
        echo "seed $2: exit code $code, $(grep -Eo 'end="[^"]*"( link=[a-zA-Z]*)?' <<< "$summary") $(grep -m 1 '^Assert' ../out)"
    fi
    rm -rf "$directory"
    exit $next
fi

if [ $# -lt 3 ] || ! [[ "$1" =~ ^[0-9]+$ && "$2" =~ ^[0-9]+$ ]] || [ "$2" -lt "$1" ]; then
    sed -n '2,8s/^# *//p' "$0" >&2
    exit 2
fi
if ! grep -q SIM_SEED "$3"; then
    echo "$3 is not from a build with -DFPRIME_USE_SIMULATED_OS=ON" >&2
    exit 2
fi
first="$1" last="$2" deployment="$(absolute "$3")"
[ -z "${SIM_SCRIPT:-}" ] || export SIM_SCRIPT="$(absolute "$SIM_SCRIPT")"
failures="$(mktemp)"
seq "$first" "$last" | xargs -P "${JOBS:-4}" -I{} bash "$(absolute "$0")" --one {} "$deployment" "${@:4}" | tee "$failures"
status=${PIPESTATUS[1]}
failed=$(($(wc -l < "$failures")))
rm -f "$failures"
[ "$status" -eq 0 ] || exit 2
echo "$failed of $((last - first + 1)) seeds"
[ "$failed" -eq 0 ]
