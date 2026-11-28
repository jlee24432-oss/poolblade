#!/bin/bash
# Runs the tests that need no sound card on a Mac, one group at a time so that a crash in one does not hide the rest,
# and writes what failed to mac-results.txt. A group that crashes is run once more under the debugger to say where.
#   tools/mac-tests.sh <folder with the test programs>
bin="$1"
out=mac-results.txt
: > "$out"
# gives up on a command after so many seconds (macOS has no timeout of its own)
limit() { perl -e 'alarm shift; exec @ARGV' "$@"; }
where() {    # where <program> <argument>: the stack at the crash
    limit 300 lldb -b -o "settings set target.run-args \"$2\"" -o "process launch -e /dev/null" -k "bt 30" -k "quit" -o "quit" "$1" < /dev/null 2>&1 \
        | grep -E "stop reason|frame #" | sed -E 's/0x[0-9a-f]{16} //; s/ at \/Users\/runner\/work\/[^/]+\/[^/]+\// at /' | head -n 32
}

groups=$(grep -h -o -E '^TEST \("[^":]+:' Tests/Engine*.cpp | sed -E 's/^TEST \("//' | sort -u)
tests=0; checks=0; failed=0; crashed=0
while IFS= read -r g; do
    limit 900 "$bin/EngineTest" "$g" > group.log 2> /dev/null
    code=$?
    cat group.log >> engine.log
    last=$(tail -n 1 group.log)
    if [[ "$last" =~ ([0-9]+)\ tests,\ ([0-9]+)\ checks,\ ([0-9]+)\ failures ]]; then
        tests=$((tests + BASH_REMATCH[1])); checks=$((checks + BASH_REMATCH[2])); failed=$((failed + BASH_REMATCH[3]))
        if [ "${BASH_REMATCH[3]}" != "0" ]; then
            echo "== $g ${BASH_REMATCH[3]} failures" >> "$out"
            grep -E "FAILED" group.log | sed -E 's/^ +//' | cut -c 1-170 | head -n 12 >> "$out"
        fi
    else
        crashed=$((crashed + 1))
        echo "== $g ended with $code; last: $(echo "$last" | cut -c 1-120)" >> "$out"
        grep -E "FAILED" group.log | sed -E 's/^ +//' | cut -c 1-170 | head -n 6 >> "$out"
        where "$bin/EngineTest" "$g" >> "$out"
    fi
done <<< "$groups"
echo "EngineTest: $tests tests and $checks checks ran to the end, $failed failures, $crashed groups did not finish" | tee -a "$out"

# Plug-in runs print private account details on stderr: it is never shown
limit 900 "$bin/HostTest" --clap > host.log 2> /dev/null
code=$?
echo "== HostTest --clap ended with $code; last: $(tail -n 1 host.log | cut -c 1-120)" >> "$out"
grep -E "FAILED" host.log | sort | uniq -c | head -n 20 >> "$out"
if [ $code -gt 128 ]; then where "$bin/HostTest" --clap >> "$out"; fi

[ "$failed" = "0" ] && [ "$crashed" = "0" ] && [ "$code" = "0" ]