#!/bin/sh
# Generated and maintained by Claude; not reviewed by Jakubisek.
# Compares the automata (through the test runner run_world) with the reference
# evaluator (tools/esk_rules.py) on every world in tests/worlds and
# tests/worlds/machines, or in the folders given:
#   - the wishes of each world as loaded, and what their contests decided,
#   - the whole world and the score after each of the first ticks (TICKS, or
#     three periods for a machine if that is more), after the player's
#     actions of WORLD.keys if there is one,
#   - for a machine, that the world after one period (a warm-up) is the same
#     after two and after three periods,
#   - that the same run, with the automata replaced after every step by one
#     decoded from its own snapshot, gives exactly the same listing,
#   - that a long run (LONG ticks, long enough for the cache to find, record
#     and follow periodic regions) gives the same listing with caching on as
#     with caching off, and that no tick wrote into a replayed region; its keys are
#     the world's keys, then 130 ticks (so the cache can cache regions), then
#     the world's keys again, so the player's actions also reach cached regions.
#   tools/crosscheck.sh RUN_WORLD [FOLDER...]
#     (make crosscheck builds and passes it; make fuzz passes generated worlds)
# Environment:
#   TICKS   ticks compared with the evaluator (default 20)
#   LONG    ticks of the cached run (default 320)
#   FAILED  a folder: every world that differs is copied there, with its keys
RUN=${1:?usage: tools/crosscheck.sh RUN_WORLD [FOLDER...]}
shift
RUN=$(cd "$(dirname "$RUN")" && pwd)/$(basename "$RUN")
folders=""
for d in "$@"; do folders="$folders $(cd "$d" && pwd)" || exit 1; done
if [ -n "$FAILED" ]; then mkdir -p "$FAILED" && FAILED=$(cd "$FAILED" && pwd); fi
cd "$(dirname "$0")/.." || exit 1
if [ -z "$folders" ]; then folders="tests/worlds tests/worlds/machines"; fi
TICKS=${TICKS:-20}
LONG=${LONG:-320}
pass=0; fail=0
tmp=${TMPDIR:-/tmp}/crosscheck.$$

# prints the tiles of one tick from a --cells listing (not its score, which
# keeps growing from period to period)
tick_block() {
    awk -v k="tick $2" '$0 == k { on = 1; next } /^(tick|action) / { on = 0 } on && !/^score /' "$1"
}

# compares two outputs; on a difference prints the world, a title and the diff
same() {
    printf '%s\n' "$2" > "$tmp.expected"
    printf '%s\n' "$3" > "$tmp.got"
    if cmp -s "$tmp.expected" "$tmp.got"; then return 0; fi
    echo "DIFFERS: $1 ($4)"
    diff "$tmp.expected" "$tmp.got" | sed 's/^/    /' | head -20
    return 1
}

for folder in $folders; do
    for f in "$folder"/*.txt; do
        [ -f "$f" ] || continue
        ok=1
        same "$f" "$(python3 tools/esk_rules.py "$f" --wishes 2>&1)" "$("$RUN" "$f" --wishes 2>&1)" "wishes" || ok=0

        ticks=$TICKS
        period=$(basename "$f" | sed -n 's/^\([0-9][0-9]*\)t_.*/\1/p')
        case "$f" in */tests/worlds/machines/*|tests/worlds/machines/*) ;; *) period= ;; esac
        if [ -n "$period" ] && [ $((3 * period)) -gt "$ticks" ]; then ticks=$((3 * period)); fi
        keys=""
        if [ -f "${f%.txt}.keys" ]; then keys=$(cat "${f%.txt}.keys"); fi
        "$RUN" "$f" --cells "$ticks" -i "$keys" > "$tmp.cells" 2>&1
        same "$f" "$(python3 tools/esk_rules.py "$f" --cells "$ticks" -i "$keys" 2>&1)" "$(cat "$tmp.cells")" "first $ticks ticks" || ok=0

        same "$f" "$(cat "$tmp.cells")" "$("$RUN" "$f" --cells "$ticks" -i "$keys" --reload 2>&1)" "reloaded after every step" || ok=0

        late=""
        if [ -n "$keys" ]; then late="$keys$(printf '%130s' '' | tr ' ' '.')$keys"; fi
        same "$f" "$("$RUN" "$f" --cells $LONG -i "$late" 2>&1)" "$("$RUN" "$f" --cells $LONG -i "$late" --cache 2>&1)" "$LONG ticks, cached" || ok=0

        if [ -n "$period" ]; then
            first=$(tick_block "$tmp.cells" "$period")
            same "$f" "$first" "$(tick_block "$tmp.cells" $((2 * period)))" "period $period, second period" || ok=0
            same "$f" "$first" "$(tick_block "$tmp.cells" $((3 * period)))" "period $period, third period" || ok=0
        fi

        if [ $ok -eq 1 ]; then pass=$((pass + 1)); else fail=$((fail + 1)); fi
        if [ $ok -eq 0 ] && [ -n "$FAILED" ]; then cp "$f" "${f%.txt}.keys" "$FAILED"/ 2>/dev/null; fi
    done
done
rm -f "$tmp.expected" "$tmp.got" "$tmp.cells"
echo "crosscheck: $pass identical, $fail different"
[ "$fail" -eq 0 ]
