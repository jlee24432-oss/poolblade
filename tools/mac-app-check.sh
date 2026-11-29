#!/bin/bash
# Starts Loopblade.app the way a double-click does and says what happened: whether it stayed up, whether it found the
# plug-ins inside itself, and whether it closed when asked. Its data goes to a folder of its own and it makes no sound.
# A picture of the screen is left in app-screen.png. Nobody looks at the window: this shows that the application
# starts, not that it looks right.
#   tools/mac-app-check.sh <Loopblade.app>
app="$1"
data=$(mktemp -d)
limit() { perl -e 'alarm shift; exec @ARGV' "$@"; }
bad=0

# what a Mac would say to someone who downloaded it (an application signed without a name is turned away until allowed)
echo "Gatekeeper: $(spctl -a -vv "$app" 2>&1 | head -n 1 | sed -E 's/^.*Loopblade\.app: //' | cut -c 1-80)"

open -n "$app" --args --data "$data" --silent
code=$?
if [ $code -ne 0 ]; then
    echo "FAILED: the Mac would not open it ($code)"
    exit 1
fi
# long enough to look through the plug-ins inside it on a slow machine
pid=""
for i in $(seq 1 12); do
    sleep 5
    pid=$(pgrep -n -x Loopblade)
    [ -z "$pid" ] && break
    found=$(grep -r -h -a -o -E "Contents/Resources/Homebrew/[A-Za-z0-9 _-]+\.vst3" "$data" 2> /dev/null | sed -E 's/^.*\///; s/\.vst3$//' | sort -u | tr '\n' ' ')
    [ "$(echo "$found" | wc -w)" -ge 7 ] && break
done
if [ -z "$pid" ]; then
    echo "FAILED: it was not running $((i * 5)) seconds after it was opened"
    ls "$data" | head -n 10
    exit 1
fi
echo "running after $((i * 5)) seconds; in front: $(limit 20 osascript -e 'tell application "System Events" to get name of first process whose frontmost is true' 2>&1 | cut -c 1-60)"
echo "windows: $(limit 20 osascript -e 'tell application "System Events" to get name of every window of process "Loopblade"' 2>&1 | cut -c 1-80)"
if [ -n "$found" ]; then
    echo "found inside itself: $found"
else
    echo "FAILED: it listed none of the plug-ins inside itself"
    bad=1
fi
screencapture -x app-screen.png 2> /dev/null && echo "picture of the screen kept"

# asked to close, as the Quit menu does
limit 20 osascript -e 'tell application id "com.Homebrew.Loopblade" to quit' > /dev/null 2>&1
for j in $(seq 1 15); do
    kill -0 "$pid" 2> /dev/null || break
    sleep 1
done
if kill -0 "$pid" 2> /dev/null; then
    echo "FAILED: still running fifteen seconds after it was asked to close; stopped"
    kill -9 "$pid"
    bad=1
else
    echo "closed when asked, within $j seconds"
fi
# "Loopblade log.txt" in that folder is the ordinary log; a crash leaves "Crash ....txt"
reports=$(find "$data/Crash reports" -type f -name "Crash *" 2> /dev/null | wc -l | tr -d ' ')
[ "$reports" != "0" ] && { echo "FAILED: it left $reports crash reports"; bad=1; }
exit $bad
