#!/bin/bash
# tools/bundle-homebrew.ps1 for a Mac: puts Loopblade's own copies of the Homebrew plug-ins beside Loopblade, where it
# looks for the plug-ins that are part of the program. Only those that have been built whole are copied; each is named.
#   tools/bundle-homebrew.sh <the Homebrew build folder> <the folder Loopblade is in>
built="$1"
bin="$2"
mkdir -p "$bin/Homebrew"
find "$built" -type d -name "*.vst3" -path "*_artefacts/*" -prune | sort | while IFS= read -r plugin; do
    name=$(basename "$plugin")
    # a bundle whose program did not link is only an empty shell
    if [ -z "$(find "$plugin/Contents/MacOS" -type f 2> /dev/null | head -n 1)" ]; then continue; fi
    rm -rf "$bin/Homebrew/$name"
    cp -R "$plugin" "$bin/Homebrew/"
    echo "$name"
done