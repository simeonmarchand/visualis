#!/usr/bin/env bash
# fetch-bibles.sh: downloads the bundled translations (KJV, BSB, WEB, LSV) in USFX from
# eBible.org into data/bibles/ (git-ignored), or $VISUALIS_BIBLE_DOWNLOADS, and checks each
# against its pinned SHA-256. CMake then builds bibles.sqlite from them (tools/bible-build).
# The license checks for each translation are on #202 and in THIRD_PARTY_NOTICES.
#
# eBible.org regenerates its files now and then. When a check fails, compare the new text with
# the old before updating its pin: the pin is what decides which text ships.
set -euo pipefail
cd "$(dirname "$0")/.."
dest=${VISUALIS_BIBLE_DOWNLOADS:-data/bibles}

# eBible.org id, then the SHA-256 of <id>_usfx.xml inside its zip.
pins=(
    "eng-kjv2006 e2c45a1f6afbdc3463fd7aa51fcb138e79a4e60f9132884d3b9b9fb22012f4d8"
    "engbsb f78ac41e8f20ec80ca78d8c56648faceb9572d6412ae49cef94b8d407983d117"
    "eng-web 998b72a14fb958505f65354a204ad05fb4fc698ecd36995af8fa5291f17c50f8"
    "englsv 7eca02fecd79a7200e46cfa9b7bcc9de7a4f901ce8ef355b8f9f34ab69a2e140"
)

sha256() {
    if command -v sha256sum > /dev/null; then sha256sum "$1" | cut -d' ' -f1; else shasum -a 256 "$1" | cut -d' ' -f1; fi
}

# CMake builds bibles.sqlite only when the stamp exists, and again when it changes. It's
# rewritten only when a file was downloaded, so a run that changes nothing rebuilds nothing.
stamp="$dest/fetched.stamp"
mkdir -p "$dest"
[[ -f $stamp && $(cat "$stamp") == "$(printf '%s\n' "${pins[@]}")" ]] || rm -f "$stamp"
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
    rm -f "$zip" "$stamp"
    echo "$id: downloaded and checked"
done
[[ -f $stamp ]] || printf '%s\n' "${pins[@]}" > "$stamp"
