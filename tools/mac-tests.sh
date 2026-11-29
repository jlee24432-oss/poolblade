#!/bin/bash
# Runs the tests that need no sound card on a Mac, one group at a time so that a crash in one does not hide the rest,
# and writes what failed to mac-results.txt. A group that crashes is run once more under the debugger to say where.
#   tools/mac-tests.sh <folder with the test programs>
bin="$1"
out=mac-results.txt
: > "$out"
# gives up on a command after so many seconds (macOS has no timeout of its own)
limit() { perl -e 'alarm shift; exec @ARGV' "$@"; }
where() {    # where <program> <arguments>: the stack at the crash
    local program="$1" said=""
    shift
    for a in "$@"; do said="$said \"$a\""; done
    limit 900 lldb -b -o "settings set target.run-args$said" -o "process launch -e /dev/null" -k "bt 30" -k "quit" -o "quit" "$program" < /dev/null 2>&1 \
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

# The window tests need a screen: GitHub's Macs have a desktop. Thirty seconds of random use at the end, as on Windows.
# A Mac lets a program that is not in front nap: its timers and sleeps run late. Switched off for this run, to see how
# much of what fails is that.
defaults write -g NSAppSleepDisabled -bool YES
mkdir -p shots
# GitHub's Macs draw at about twenty frames a second: what only judges speed prints its number and is not judged
# perl by name, not through limit: the number kept below must be the test's own
LB_SLOW_MACHINE=1 perl -e 'alarm shift; exec @ARGV' 1500 "$bin/WindowTest" "$PWD/shots" 30 > window.log 2> /dev/null &
wpid=$!
# A menu closes itself when its program is not the one in front, and a program started from a script cannot put
# itself in front on a new macOS: it has to be put there from outside. Asked again every few seconds, in case
# something else takes the front; what was in front before, and the first refusal, go in the notes.
front() { limit 20 osascript -e 'tell application "System Events" to get name of first process whose frontmost is true' 2>&1 | cut -c 1-100; }
sleep 4
echo "in front before asking: $(front)" >> "$out"
asked=0; began=$SECONDS; stuck=0
while kill -0 $wpid 2> /dev/null; do
    # half as long again as a whole run takes: it is stuck. Where its main thread stands is noted, and it is stopped.
    if [ $((SECONDS - began)) -gt 900 ]; then
        stuck=1
        echo "== WindowTest was stuck after fifteen minutes; its main thread:" >> "$out"
        limit 60 sample $wpid 2 2> /dev/null | sed -n '/Call graph:/,/Total number in stack/p' | grep -v '^ *$' | cut -c 1-150 | sed -n '2,70p' >> "$out"
        kill -9 $wpid
        break
    fi
    said=$(limit 20 osascript -e "tell application \"System Events\" to set frontmost of (first process whose unix id is $wpid) to true" 2>&1)
    if [ $asked = 0 ]; then
        echo "asked for the front: ${said:-done}; in front after: $(front)" | cut -c 1-200 >> "$out"
        asked=1
    fi
    sleep 5
done
wait $wpid
wcode=$?
echo "== WindowTest ended with $wcode; last: $(tail -n 1 window.log | cut -c 1-120)" >> "$out"
echo "sections: $(grep -c -E ' ok +[0-9]+ ms$' window.log) ok, $(grep -c -E ' FAIL +[0-9]+ ms$' window.log) failed" >> "$out"
grep -E ' FAIL +[0-9]+ ms$' window.log | sed -E 's/ +FAIL +[0-9]+ ms$//' | cut -c 1-60 | tr '\n' ';' >> "$out"
echo >> "$out"
grep -E "FAILED" window.log | sed -E 's/^ +//' | cut -c 1-150 | sort | uniq -c | sort -rn | head -n 150 >> "$out"
# what the tests said on the way ("no menu open for ...")
grep -E '^    [a-z]' window.log | cut -c 1-110 | sort | uniq -c | sort -rn | head -n 25 >> "$out"
if [ $wcode -gt 128 ] && [ $stuck = 0 ]; then where "$bin/WindowTest" "$PWD/shots" 30 >> "$out"; fi

echo "---- window.log"
cat window.log
[ "$failed" = "0" ] && [ "$crashed" = "0" ] && [ "$code" = "0" ] && [ "$wcode" = "0" ]
