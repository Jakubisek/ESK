#!/bin/sh
# Generated and maintained by Claude; not reviewed by Jakubisek.
# Compares the automata (through the test runner run_world) with the reference
# evaluator (tools/esk_rules.py) on every world in tests/worlds and
# tests/worlds/machines. For now it compares the wishes of each world as loaded,
# and what their contests decided.
#   tools/crosscheck.sh RUN_WORLD      (make crosscheck builds and passes it)
cd "$(dirname "$0")/.." || exit 1
RUN=${1:?usage: tools/crosscheck.sh RUN_WORLD}
pass=0; fail=0
for f in tests/worlds/*.txt tests/worlds/machines/*.txt; do
    expected=$(python3 tools/esk_rules.py "$f" --wishes 2>&1)
    got=$("$RUN" "$f" --wishes 2>&1)
    if [ "$expected" = "$got" ]; then
        pass=$((pass + 1))
    else
        fail=$((fail + 1))
        echo "DIFFERS: $f"
        printf '%s\n' "$expected" > /tmp/crosscheck_expected.$$
        printf '%s\n' "$got" > /tmp/crosscheck_got.$$
        diff /tmp/crosscheck_expected.$$ /tmp/crosscheck_got.$$ | sed 's/^/    /' | head -20
        rm -f /tmp/crosscheck_expected.$$ /tmp/crosscheck_got.$$
    fi
done
echo "crosscheck: $pass identical, $fail different"
[ "$fail" -eq 0 ]
