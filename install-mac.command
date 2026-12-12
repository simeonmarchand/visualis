#!/bin/zsh
# Double-click in Finder to build Visualis and install it to /Applications. It skips the tests, which
# main already passed; run ./scripts/package-mac.sh without --skip-tests for a package to hand out.
# Finder opens .command files in Terminal; the window stays open at the end so you can read the result.
cd "${0:A:h}"
./scripts/package-mac.sh --install --skip-tests
result=$?
echo
if (( result == 0 )); then
    echo "Done. Open Visualis from Launchpad or Spotlight."
else
    echo "Install failed (exit $result); see the messages above."
fi
read -k1 "?Press any key to close."
