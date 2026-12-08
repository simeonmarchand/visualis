#!/usr/bin/env bash
# fetch-bibles.sh: downloads the bundled translations (KJV, BSB, WEB, LSV) in USFX from
# eBible.org into data/bibles/ (git-ignored), or $VISUALIS_BIBLE_DOWNLOADS, and checks each
# against its pinned SHA-256. CMake then builds bibles.sqlite from them (tools/bible-build).
# The license checks for each translation are on #202 and in THIRD_PARTY_NOTICES.
#
# eBible.org regenerates its files now and then. When a check fails, compare the new text with
# the old before updating its pin: the pin is what decides which text ships. One way (#240): diff
# the two XMLs with Strong's numbers stripped (sed -E 's/ s="[^"]*"//g'), and compare the tables
# of bible-build's output (verses, books, translations) for the old and the new set.
set -euo pipefail
cd "$(dirname "$0")/.."
dest=${VISUALIS_BIBLE_DOWNLOADS:-data/bibles}

# eBible.org id, then the SHA-256 of <id>_usfx.xml inside its zip.
pins=(
    "eng-kjv2006 e2c45a1f6afbdc3463fd7aa51fcb138e79a4e60f9132884d3b9b9fb22012f4d8"
    "engbsb b8cdaf3e3a523e9aaa35ff7d70849f8e2116829cdc545dd10b57e1b968c52e5e"
    "eng-web 2901bddff8990b4f4d12b37cbbb5d79a5988f7fae390ed3bbc20b4c9ca2f4af7"
    "englsv 02553dda100c888f6a2466e6ba18b2b2d774cd9005cd8a35682bc70e6ebb527f"
)

sha256() {
    if command -v sha256sum > /dev/null; then sha256sum "$1" | cut -d' ' -f1; else shasum -a 256 "$1" | cut -d' ' -f1; fi
}

# CMake builds bibles.sqlite only when the stamp exists, and again when it changes. It's
# rewritten only when a file was downloaded or the pins changed, so a run that changes nothing
# rebuilds nothing. It's never deleted, and it's written only once every file matches its pin: a
# build directory configured with Bibles depends on it, so a failed run must leave that build
# its last good bibles.sqlite rather than a missing file (#247).
stamp="$dest/fetched.stamp"
mkdir -p "$dest"
downloaded=
for pin in "${pins[@]}"; do
    read -r id want <<< "$pin"
    xml="$dest/$id/${id}_usfx.xml"
    if [[ -f $xml && $(sha256 "$xml") == "$want" ]]; then
        echo "$id: already here"
        continue
    fi
    zip="$dest/${id}_usfx.zip"
    curl -sSfL --retry 3 -A "visualis-build" -o "$zip" "https://ebible.org/Scriptures/${id}_usfx.zip"
    # Only the USFX file comes out of the zip, and it's checked before anything reads it.
    mkdir -p "$dest/$id"
    unzip -p "$zip" "${id}_usfx.xml" > "$xml.download"
    got=$(sha256 "$xml.download")
    if [[ $got != "$want" ]]; then
        echo "fetch-bibles: ${id}_usfx.xml doesn't match its pin" >&2
        echo "  expected $want" >&2
        echo "  got      $got (left in $xml.download)" >&2
        exit 1
    fi
    mv "$xml.download" "$xml"
    rm -f "$zip"
    downloaded=1
    echo "$id: downloaded and checked"
done
if [[ -n $downloaded || ! -f $stamp || $(cat "$stamp") != "$(printf '%s\n' "${pins[@]}")" ]]; then
    printf '%s\n' "${pins[@]}" > "$stamp.tmp"
    mv "$stamp.tmp" "$stamp"
fi
