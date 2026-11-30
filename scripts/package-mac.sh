#!/bin/zsh
# package-mac.sh [--with-spike]: build a self-contained Visualis.app that runs on a Mac without
# Homebrew or Qt, and zip it into build/package/. With --with-spike, also package the P1 output
# spike, the test clips and church-p1-run.sh for the hardware checks in #1 (see
# docs/church-visit-checklist.md).
#
# Homebrew's Qt is arm64-only and needs macOS 14.4+, so the result runs only on an Apple Silicon
# Mac on Sonoma 14.4 or later. It's ad-hoc signed, not Developer ID signed (that's Phase 7), so
# the first launch has to go through right-click > Open.
set -euo pipefail
cd "${0:A:h}/.."
root=$PWD
qtbin=/opt/homebrew/opt/qt/bin
with_spike=0
[[ ${1:-} == --with-spike ]] && with_spike=1

version=$(sed -nE 's/^project\(visualis VERSION ([0-9.]+).*/\1/p' CMakeLists.txt)
rev=$(git rev-parse --short HEAD)
name="Visualis-$version-$rev-macos-arm64"
out=build/package
rm -rf "$out/$name" && mkdir -p "$out/$name"

fail() { echo "package-mac: $*" >&2; exit 1; }

# A file's load-command dependencies.
deps() { otool -L "$1" | tail -n +2 | awk '{print $1}'; }

# Where a dependency of file $2 resolves inside bundle $1, or nothing if it can't. @rpath means
# Contents/Frameworks (macdeployqt sets every rpath there).
resolve() {
    local bundle=$1 file=$2 dep=$3
    case $dep in
        @rpath/*) print -r -- "$bundle/Contents/Frameworks/${dep#@rpath/}" ;;
        @loader_path/*) print -r -- "${file:h}/${dep#@loader_path/}" ;;
        @executable_path/*) print -r -- "$bundle/Contents/MacOS/${dep#@executable_path/}" ;;
        /System/*|/usr/lib/*) print -r -- "$dep" ;;
    esac
}

# Fails unless every dependency of every Mach-O file in the bundle is macOS's own or resolves to a
# file inside the bundle.
check_self_contained() {
    local bundle=$1 f dep target bad=()
    for f in $(find "$bundle/Contents" -type f \( -perm -u+x -o -name '*.dylib' \)); do
        file -b "$f" | grep -q Mach-O || continue
        for dep in $(deps "$f"); do
            target=$(resolve "$bundle" "$f" "$dep")
            case $target in
                /System/*|/usr/lib/*) ;;
                "$bundle"/*) [[ -e $target ]] || bad+=("${f#$bundle/}: $dep") ;;
                *) bad+=("${f#$bundle/}: $dep") ;;
            esac
        done
    done
    (( ${#bad} == 0 )) || { printf '  %s\n' "${bad[@]:0:20}" >&2; fail "$bundle isn't self-contained"; }
}

# macdeployqt copies every plugin Qt has, including some (3D, timeline, virtual keyboard, PDF)
# without the frameworks they need, and nothing here uses those. A plugin with an @rpath
# dependency the bundle lacks is removed, and listed, with the Resources/qml symlinks to it.
# check_required then fails the package if anything the app does need was among them.
prune_unresolved_plugins() {
    local bundle=$1 f dep removed=()
    for f in $(find "$bundle/Contents/PlugIns" -name '*.dylib'); do
        for dep in $(deps "$f" | grep '^@rpath/'); do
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
    local bundle=$1 qmldir=$2 p module dir plugin
    shift 2
    for p in platforms/libqcocoa.dylib multimedia/libdarwinmediaplugin.dylib "$@"; do
        [[ -e $bundle/Contents/PlugIns/$p ]] || fail "$bundle is missing PlugIns/$p"
    done
    for module in $(sed -nE 's/^import (Qt[A-Za-z0-9.]*).*/\1/p' "$qmldir"/*.qml | sort -u); do
        dir=$bundle/Contents/Resources/qml/${module//.//}
        [[ -f $dir/qmldir ]] || fail "$bundle is missing the QML module $module"
        for plugin in $(sed -nE 's/^(optional )?plugin ([A-Za-z0-9_]+).*/\2/p' "$dir/qmldir"); do
            [[ -e $dir/lib$plugin.dylib ]] || fail "$bundle is missing $module's plugin lib$plugin.dylib"
        done
    done
}

# macdeployqt copies Qt's frameworks, plugins and the QML modules the app imports into the bundle.
# Copying breaks the build's signatures, and arm64 code won't run unsigned, so the bundle is
# signed again (ad hoc). The rpath warnings it prints are for the plugins pruned below.
deploy() {
    local bundle=$1 qmldir=$2
    shift 2
    "$qtbin/macdeployqt" "$bundle" -qmldir="$qmldir" -libpath=/opt/homebrew/opt/qt/lib > "$out/macdeployqt.log" 2>&1 \
        || { tail -20 "$out/macdeployqt.log" >&2; fail "macdeployqt failed on $bundle"; }
    prune_unresolved_plugins "$bundle"
    check_required "$bundle" "$qmldir" "$@"
    codesign --force --deep --sign - "$bundle"
    codesign --verify --deep --strict "$bundle"
    check_self_contained "$bundle"
}

echo "== Visualis $version ($rev)"
cmake --preset release > /dev/null
cmake --build --preset release
ctest --preset release --output-on-failure > "$out/ctest.log" 2>&1 \
    || { tail -30 "$out/ctest.log" >&2; fail "tests failed; not packaging a red tree"; }
tail -1 "$out/ctest.log"
cp -R build/release/app/Visualis.app "$out/$name/"
deploy "$out/$name/Visualis.app" app/qml sqldrivers/libqsqlite.dylib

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
fi

cp docs/church-visit-checklist.md "$out/$name/"
(cd "$out" && rm -f "$name.zip" && ditto -c -k --keepParent "$name" "$name.zip")
echo "== $root/$out/$name.zip ($(du -h "$out/$name.zip" | cut -f1))"
