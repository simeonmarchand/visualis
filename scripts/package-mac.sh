#!/bin/zsh
# package-mac.sh [--with-spike] [--install] [--skip-tests] [--print-identity] builds a
# self-contained Visualis.app that runs on a Mac without Homebrew or Qt, and zips it into
# build/package/. With --with-spike, it also packages the P1 output spike, the test clips and
# church-p1-run.sh for the hardware checks in #1. docs/church-visit-checklist.md describes those
# checks. With --install, it also replaces /Applications/Visualis.app with the new app. A build
# made on this Mac isn't quarantined, so it opens without Gatekeeper prompts.
# --skip-tests is for quick installs on this Mac only; a package for anyone else should run them.
# With --print-identity, it prints which identity would sign the app and exits.
#
# The script signs with $VISUALIS_SIGN_IDENTITY if it is set, where `-` means ad hoc. Otherwise it
# signs with the "Visualis Local" certificate if this Mac has one. README.md says how to make that
# certificate. If neither exists, it signs ad hoc. An ad-hoc signature changes with every build, so
# the Keychain asks for the password again after each install. A certificate's signature stays the
# same, so one "Always Allow" covers every later install.
#
# Homebrew's Qt is arm64-only and needs macOS 14.4+, so the result runs only on an Apple Silicon
# Mac on Sonoma 14.4 or later. It isn't signed with a Developer ID, and #356 tracks that. On another
# Mac, the first launch has to go through System Settings > Privacy & Security > Open Anyway.
set -euo pipefail
cd "${0:A:h}/.."
root=$PWD
qtbin=/opt/homebrew/opt/qt/bin
with_spike=0
install=0
skip_tests=0
print_identity=0
for arg in "$@"; do
    case $arg in
        --with-spike) with_spike=1 ;;
        --install) install=1 ;;
        --skip-tests) skip_tests=1 ;;
        --print-identity) print_identity=1 ;;
        *) echo "usage: package-mac.sh [--with-spike] [--install] [--skip-tests] [--print-identity]" >&2; exit 2 ;;
    esac
done

# Sets sign_identity to the value passed to codesign --sign, and sign_label to a readable name for
# it. The script passes a "Visualis Local" certificate from the Keychain by its SHA-1, so two
# certificates with that name don't make the identity ambiguous to codesign. The first one listed
# is used.
pick_sign_identity() {
    local listing hash all
    if [[ ${VISUALIS_SIGN_IDENTITY:-} == - ]]; then
        sign_identity=- sign_label="ad hoc"
    elif [[ -n ${VISUALIS_SIGN_IDENTITY:-} ]]; then
        sign_identity=$VISUALIS_SIGN_IDENTITY sign_label=$VISUALIS_SIGN_IDENTITY
    elif ! listing=$(security find-identity -v -p codesigning 2> /dev/null); then
        echo "package-mac: couldn't list this Mac's signing identities; signing ad hoc" >&2
        sign_identity=- sign_label="ad hoc"
    elif hash=$(print -r -- "$listing" | sed -nE 's/^ *[0-9]+\) ([0-9A-F]{40}) "Visualis Local"$/\1/p' | head -1) \
        && [[ -n $hash ]]; then
        sign_identity=$hash sign_label="Visualis Local ($hash)"
    else
        # -v leaves out a certificate that isn't trusted. Trusting the certificate is the step most
        # often missed.
        all=$(security find-identity -p codesigning 2> /dev/null) || all=
        if [[ $all == *'"Visualis Local"'* ]]; then
            echo "package-mac: \"Visualis Local\" isn't valid for code signing; in Keychain Access set its Trust > Code Signing to Always Trust (README.md); signing ad hoc" >&2
        fi
        sign_identity=- sign_label="ad hoc"
    fi
}
pick_sign_identity
if (( print_identity )); then
    print -r -- "$sign_label"
    exit 0
fi

version=$(sed -nE 's/^project\(visualis VERSION ([0-9.]+).*/\1/p' CMakeLists.txt)
rev=$(git rev-parse --short HEAD)
name="Visualis-$version-$rev-macos-arm64"
# So an untested zip can't be mistaken for one to hand out.
(( skip_tests )) && name+=-untested
out=build/package
fail() { echo "package-mac: $*" >&2; exit 1; }

# Takes the lock file $2 into the variable named $1 until this script exits, or fails with $3. The
# file is created first, so a flock failure can only mean another run holds it.
zmodload zsh/system
take_lock() {
    mkdir -p "${2:h}" && touch "$2" || fail "can't create the lock file $2"
    zsystem flock -t 0 -f $1 "$2" 2> /dev/null || fail "$3"
}

# Two runs at once share the build folders and build/package and break each other's bundle, so a
# second run in this checkout refuses to start.
take_lock lock_fd "$out/.lock" "another package-mac.sh run is going in this checkout; wait for it to finish"
rm -rf "$out/$name" || fail "can't remove the old $out/$name"
mkdir -p "$out/$name"

dest=/Applications/Visualis.app
old=/Applications/.Visualis.app.old
# Replacing a running app's files under it can crash it mid-service. A moved bundle's process keeps
# its original path in its arguments, so this still matches after the rename aside below; $old
# covers a copy that a past run kept because it was opened during the install.
app_running() { pgrep -qf "^($dest|$old)/"; }
# Checked now so an open app stops the run before minutes of building, and again before the swap.
(( install )) && app_running && fail "Visualis is running from $dest; quit it and run again"

# Colors ctest's Passed and Failed lines when writing to a terminal.
color_results() {
    local line green=$'\e[32m' red=$'\e[31m' reset=$'\e[0m'
    [[ -t 1 ]] || { cat; return; }
    while IFS= read -r line; do
        case $line in
            *' Passed '*|*', 0 tests failed '*) print -r -- "$green$line$reset" ;;
            *'***'*|*' Failed'*|*'tests failed'*) print -r -- "$red$line$reset" ;;
            *) print -r -- "$line" ;;
        esac
    done
}

# The checks below must fail closed. zsh's errexit doesn't see a failure inside `for x in $(...)`,
# so every listing is captured by an assignment first, which does stop the script when it fails.

# The Mach-O files in bundle $1 (executables and dylibs), one per line.
macho_files() {
    local f kind listing
    listing=$(find "$1/Contents" -type f \( -perm -u+x -o -name '*.dylib' \))
    for f in ${(f)listing}; do
        [[ -r $f ]] || fail "can't read $f"
        kind=$(file -b "$f")
        [[ $kind == *"cannot open"* || $kind == *ERROR* ]] && fail "file can't classify $f: $kind"
        [[ $kind == *Mach-O* ]] && print -r -- "$f"
    done
    return 0
}

# A file's load-command dependencies.
deps() {
    local listing
    listing=$(otool -L "$1") || fail "otool can't read $1"
    print -r -- "$listing" | tail -n +2 | awk '{print $1}'
}

# Where a dependency of file $2 resolves inside bundle $1, after following symlinks and `..`, or
# nothing if it can't. @rpath means Contents/Frameworks (macdeployqt sets every rpath there).
resolve() {
    local bundle=$1 file=$2 dep=$3 target
    case $dep in
        /System/*|/usr/lib/*) print -r -- "$dep"; return ;;
        @rpath/*) target=$bundle/Contents/Frameworks/${dep#@rpath/} ;;
        @loader_path/*) target=${file:h}/${dep#@loader_path/} ;;
        @executable_path/*) target=$bundle/Contents/MacOS/${dep#@executable_path/} ;;
        *) return ;;
    esac
    [[ -e $target ]] && print -r -- "${target:A}"
    return 0
}

# Fails unless every dependency of every Mach-O file in the bundle is macOS's own or resolves to a
# real file inside the bundle (a symlink out of the bundle doesn't count).
check_self_contained() {
    local bundle=${1:A} f dep target files listing bad=()
    files=$(macho_files "$bundle")
    [[ -n $files ]] || fail "no Mach-O files found in $bundle"
    for f in ${(f)files}; do
        listing=$(deps "$f")
        for dep in ${(f)listing}; do
            target=$(resolve "$bundle" "$f" "$dep")
            case $target in
                /System/*|/usr/lib/*|"$bundle"/*) ;;
                *) bad+=("${f#$bundle/}: $dep") ;;
            esac
        done
    done
    (( ${#bad} == 0 )) || { printf '  %s\n' "${bad[@]:0:20}" >&2; fail "$bundle isn't self-contained"; }
}

# Launches the deployed app for a few seconds with no Qt or QML paths from outside, and fails if
# it exits early or reports a QML module or plugin it couldn't load. A static check can't see
# what QML loads at runtime (Controls picks its style when the app starts, and styles import
# other modules).
smoke_pid=
stop_smoke() {
    [[ -n $smoke_pid ]] || return 0
    kill $smoke_pid 2> /dev/null || true
    local i
    for i in {1..20}; do kill -0 $smoke_pid 2> /dev/null || break; sleep 0.25; done
    kill -9 $smoke_pid 2> /dev/null || true
    wait $smoke_pid 2> /dev/null || true
    smoke_pid=
}
# Cleanup on every exit; an interrupt also stops packaging (a handler that returns would let zsh carry on).
trap stop_smoke EXIT
trap 'stop_smoke; exit 130' INT
trap 'stop_smoke; exit 143' TERM

smoke_launch() {
    local exe=$1 log=$2 found
    shift 2
    env -u QT_PLUGIN_PATH -u QML_IMPORT_PATH -u QML2_IMPORT_PATH -u DYLD_LIBRARY_PATH -u DYLD_FRAMEWORK_PATH \
        "$exe" "$@" > "$log" 2>&1 &
    smoke_pid=$!
    sleep 8
    kill -0 $smoke_pid 2> /dev/null || { smoke_pid=; tail -20 "$log" >&2; fail "${exe:t} exited within 8 s"; }
    stop_smoke
    # grep: 0 means an error line was found, 1 means none, anything else means the log couldn't be read.
    found=0
    grep -nE 'is not installed|module .* plugin .* not found|Cannot load library|Could not load the Qt platform|failed to load component|QQmlApplicationEngine failed' "$log" >&2 || found=$?
    case $found in
        0) fail "${exe:t} couldn't load part of its QML or plugins (see $log)" ;;
        1) ;;
        *) fail "couldn't read the launch log $log" ;;
    esac
}

# macdeployqt copies every plugin Qt has, including some (3D, timeline, virtual keyboard, PDF)
# without the frameworks they need, and nothing here uses those. A plugin with an @rpath
# dependency the bundle lacks is removed, and listed, with the Resources/qml symlinks to it.
# check_required then fails the package if anything the app does need was among them.
prune_unresolved_plugins() {
    local bundle=$1 f dep plugins listing removed=()
    plugins=$(find "$bundle/Contents/PlugIns" -name '*.dylib')
    for f in ${(f)plugins}; do
        listing=$(deps "$f")
        for dep in ${(M)${(f)listing}:#@rpath/*}; do
            if [[ ! -e $bundle/Contents/Frameworks/${dep#@rpath/} ]]; then
                removed+=("${f:t}")
                rm -f "$f"
                break
            fi
        done
    done
    find "$bundle/Contents/Resources/qml" -type l ! -exec test -e {} \; -delete
    (( ${#removed} == 0 )) || echo "removed ${#removed} plugins Qt shipped without their libraries: ${removed[*]}"
}

# Fails unless the plugins the app loads at runtime are in the bundle, and every QML module
# imported from $2 has its qmldir and its plugin.
check_required() {
    local bundle=$1 qmldir=$2 p module modules dir plugin plugins qmlfiles
    shift 2
    for p in platforms/libqcocoa.dylib multimedia/libdarwinmediaplugin.dylib "$@"; do
        [[ -e $bundle/Contents/PlugIns/$p ]] || fail "$bundle is missing PlugIns/$p"
    done
    qmlfiles=("$qmldir"/**/*.qml(N))
    (( ${#qmlfiles} > 0 )) || fail "no QML files found in $qmldir"
    modules=$(sed -nE 's/^import (Qt[A-Za-z0-9.]*).*/\1/p' "${qmlfiles[@]}" | sort -u)
    [[ -n $modules ]] || fail "no Qt imports found in $qmldir"
    # The app configures Qt Quick Controls to use the Basic style at runtime via
    # QQuickStyle::setStyle("Basic") and :/qtquickcontrols2.conf.
    if print -r -- "$modules" | grep -qx 'QtQuick\.Controls'; then
        modules=$(printf '%s\nQtQuick.Controls.Basic\n' "$modules" | sort -u)
    fi
    for module in ${(f)modules}; do
        dir=$bundle/Contents/Resources/qml/${module//.//}
        [[ -f $dir/qmldir ]] || fail "$bundle is missing the QML module $module"
        plugins=$(sed -nE 's/^(optional )?plugin ([A-Za-z0-9_]+).*/\2/p' "$dir/qmldir")
        for plugin in ${(f)plugins}; do
            [[ -e $dir/lib$plugin.dylib ]] || fail "$bundle is missing $module's plugin lib$plugin.dylib"
        done
    done
}

# macdeployqt copies Qt's frameworks, plugins and the QML modules the app imports into the bundle.
# Copying breaks the build's signatures, and arm64 code won't run unsigned, so the bundle is
# signed again. The rpath warnings it prints are for the plugins pruned below.
deploy() {
    local bundle=$1 qmldir=$2
    shift 2
    "$qtbin/macdeployqt" "$bundle" -qmldir="$qmldir" -libpath=/opt/homebrew/opt/qt/lib > "$out/macdeployqt.log" 2>&1 \
        || { tail -20 "$out/macdeployqt.log" >&2; fail "macdeployqt failed on $bundle"; }
    prune_unresolved_plugins "$bundle"
    check_required "$bundle" "$qmldir" "$@"
    codesign --force --deep --sign "$sign_identity" "$bundle" \
        || fail "codesign couldn't sign $bundle with $sign_label; if the Keychain asked for its key, allow it, or set VISUALIS_SIGN_IDENTITY=- to sign ad hoc"
    codesign --verify --deep --strict "$bundle"
    # The Keychain matches on this value. With a certificate it stays the same across builds, and
    # with a cdhash it doesn't.
    codesign -d -r- "$bundle" 2>&1 | sed -nE "s/^(# )?designated => /${bundle:t} designated requirement: /p"
    check_self_contained "$bundle"
}

echo "== Visualis $version ($rev), signing with $sign_label"
# The bundled Bibles: CMake builds bibles.sqlite into the bundle only when the downloads are there.
scripts/fetch-bibles.sh > /dev/null
if (( skip_tests )); then
    # The release preset leaves the tests out of the build, so a quick install doesn't compile them.
    preset=release
    cmake --preset $preset > /dev/null
    cmake --build --preset $preset
    echo "== tests skipped (--skip-tests)"
    rm -f "$out/ctest.log"
else
    preset=release-tests
    cmake --preset $preset > /dev/null
    cmake --build --preset $preset
    echo "== tests"
    # Each test's line prints as it finishes, so a long run doesn't look hung. Tests must already
    # pass under -j8 (CLAUDE.md), which cuts the run from about 6 minutes to a fraction of that.
    ctest --preset $preset -j8 2>&1 | tee "$out/ctest.log" | color_results \
        || fail "tests failed; not packaging a red tree (full log: $out/ctest.log)"
fi
cp -R build/$preset/app/Visualis.app "$out/$name/"
[[ -s $out/$name/Visualis.app/Contents/Resources/bibles.sqlite ]] || fail "the bundle has no bibles.sqlite"
deploy "$out/$name/Visualis.app" app/qml sqldrivers/libqsqlite.dylib
smoke=$out/smoke && rm -rf "$smoke" && mkdir -p "$smoke/app"
smoke_launch "$out/$name/Visualis.app/Contents/MacOS/Visualis" "$smoke/app.log" \
    --library "$smoke/app/library" --journal "$smoke/app/journal.json" --settings-dir "$smoke/app/settings"
echo "Visualis.app launched from the bundle with no QML or plugin errors"

if (( with_spike )); then
    echo "== P1 output spike"
    spike=spikes/output
    clips=(1080p30-h264.mp4 4k30-hevc.mp4)
    cmake -S $spike -B build/spike-output -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=/opt/homebrew/opt/qt > /dev/null
    cmake --build build/spike-output
    kit="$out/$name/p1-spike"
    mkdir -p "$kit/media" "$kit/spike-logs"
    cp -R build/spike-output/visualis-output-spike.app "$kit/"
    deploy "$kit/visualis-output-spike.app" $spike/qml
    cp scripts/church-p1-run.sh "$kit/run.sh"
    cp $spike/scripts/summarize.py "$kit/"
    # The clips are generated (ffmpeg testsrc), never church media. make-test-media.sh writes
    # them into the spike's git-ignored media/ folder.
    for c in $clips; do
        [[ -f $spike/media/$c ]] || { (cd $spike && ./scripts/make-test-media.sh > /dev/null); break; }
    done
    for c in $clips; do
        [[ -f $spike/media/$c ]] || fail "no test clip $spike/media/$c"
        cp $spike/media/$c "$kit/media/"
    done
    mkdir -p "$smoke/spike"
    smoke_launch "$kit/visualis-output-spike.app/Contents/MacOS/visualis-output-spike" "$smoke/spike.log" \
        --video "$kit/media/${clips[1]}" --stage-video --backend darwin --log-dir "$smoke/spike" --settings-dir "$smoke/spike/settings"
    echo "the spike launched from the bundle with no QML or plugin errors"
fi

# Before the zip, so a refused install doesn't leave a kit that looks finished.
if (( install )); then
    staged=/Applications/.Visualis.app.new
    # Every checkout installs to the same place, so this lock is per user, not per checkout. A fixed
    # path, because $TMPDIR differs between a Finder double-click, SSH and agents' shells.
    take_lock install_fd "/tmp/visualis-install-$UID.lock" "another checkout is installing Visualis; wait for it to finish"
    # An earlier run that stopped between the two renames left the only copy at $old.
    if [[ ! -e $dest && -e $old ]]; then
        mv "$old" "$dest" || fail "the previous app is at $old; move it back to $dest"
    fi
    # Staged and checked first, then swapped in by renames, which don't touch the bundles' contents:
    # a failure at any step leaves the installed app as it was.
    rm -rf "$staged" "$old" || fail "can't remove a leftover $staged or $old"
    { ditto "$out/$name/Visualis.app" "$staged" && codesign --verify --deep --strict "$staged"; } \
        || { rm -rf "$staged"; fail "couldn't copy or verify the new app; $dest is unchanged"; }
    app_running && { rm -rf "$staged"; fail "Visualis is running from $dest; quit it and run again"; }
    moved_aside=0
    if [[ -e $dest ]]; then
        moved_aside=1
        mv "$dest" "$old" || { rm -rf "$staged"; fail "can't move the installed $dest aside; it is unchanged"; }
    fi
    if ! mv "$staged" "$dest"; then
        (( moved_aside )) || fail "couldn't install $dest; nothing was installed"
        mv "$old" "$dest" || fail "couldn't install $dest or put the previous app back; it's at $old"
        fail "couldn't install $dest; the previous app is back"
    fi
    if app_running; then
        echo "package-mac: Visualis was opened during the install; quit it, then delete $old" >&2
    else
        rm -rf "$old" || echo "package-mac: couldn't remove $old; delete it by hand" >&2
    fi
    echo "== installed $dest"
fi

installed_note=
(( install )) && installed_note="; $dest is installed"
{ cp docs/church-visit-checklist.md "$out/$name/" \
    && (cd "$out" && rm -f "$name.zip" && ditto -c -k --keepParent "$name" "$name.zip"); } \
    || fail "couldn't write the zip$installed_note"
echo "== $root/$out/$name.zip ($(du -h "$out/$name.zip" | cut -f1))"
