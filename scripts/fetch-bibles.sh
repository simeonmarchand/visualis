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

# CMake builds bibles.sqlite once the stamp exists, and again whenever it changes. Downloads are
# moved into place only after all of them pass their checks, and the stamp is then rewritten if
# anything changed. A failed run leaves the old files and stamp alone, so a configured build keeps
# its last good bibles.sqlite instead of failing on a missing stamp (#247). Until a run succeeds,
# builds use the last fully checked set, which may be from older pins.
stamp="$dest/fetched.stamp"
mkdir -p "$dest"
[[ -f $stamp ]] && trap '[[ $? == 0 ]] || echo "fetch-bibles: nothing replaced; builds keep the Bibles from the last successful run" >&2' EXIT
checked=  # ids downloaded and checked this run; a string, since bash 3.2 rejects empty arrays under set -u
for pin in "${pins[@]}"; do
    read -r id want <<< "$pin"
    xml="$dest/$id/${id}_usfx.xml"
    if [[ -f $xml && $(sha256 "$xml") == "$want" ]]; then
        rm -f "$xml.download" "$dest/${id}_usfx.zip"  # left by a failed run with other pins
        echo "$id: already here"
        continue
    fi
    zip="$dest/${id}_usfx.zip"
    curl -sSfL --retry 3 -A "visualis-build" -o "$zip" "https://ebible.org/Scriptures/${id}_usfx.zip"
    # Only the USFX file comes out of the zip, and it's checked before anything reads it.
    mkdir -p "$dest/$id"
    unzip -p "$zip" "${id}_usfx.xml" > "$xml.download"
    rm -f "$zip"
    got=$(sha256 "$xml.download")
    if [[ $got != "$want" ]]; then
        echo "fetch-bibles: ${id}_usfx.xml doesn't match its pin" >&2
        echo "  expected $want" >&2
        echo "  got      $got (left in $xml.download)" >&2
        exit 1
    fi
    checked="$checked $id"
    echo "$id: downloaded and checked"
done
# The new stamp is written before any file moves, so only renames can fail after that.
pins_text=$(printf '%s\n' "${pins[@]}")
new_stamp=
if [[ -n $checked || $(cat "$stamp" 2>/dev/null) != "$pins_text" ]]; then
    printf '%s\n' "$pins_text" > "$stamp.tmp"
    new_stamp=1
fi
trap - EXIT  # from here on files are being replaced, so "nothing replaced" would be wrong
for id in $checked; do
    mv "$dest/$id/${id}_usfx.xml.download" "$dest/$id/${id}_usfx.xml"
done
[[ -z $new_stamp ]] || mv "$stamp.tmp" "$stamp"
