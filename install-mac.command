#!/bin/zsh
# Double-click in Finder to build Visualis and install it to /Applications. The tests are skipped
# only for a clean checkout of origin/main, which normally passed them (as a debug build) before
# it landed; anything else runs them. For a package to hand out, run ./scripts/package-mac.sh,
# which always runs them.
# Finder opens .command files in Terminal; the window stays open at the end so you can read the result.
cd "${0:A:h}"
skip=()
head=$(git rev-parse HEAD 2> /dev/null)
st=$(git status --porcelain 2> /dev/null) && [[ -n $head && -z $st && $head == $(git rev-parse origin/main 2> /dev/null) ]] && skip=(--skip-tests)
./scripts/package-mac.sh --install $skip
result=$?
echo
if (( result == 0 )); then
    echo "Done. Open Visualis from Launchpad or Spotlight."
else
    echo "Install failed (exit $result); see the messages above."
fi
read -k1 "?Press any key to close."
