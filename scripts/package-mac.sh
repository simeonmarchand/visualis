#!/bin/zsh
# package-mac.sh [--with-spike]: build a self-contained Visualis.app that runs on a Mac without
# Homebrew or Qt, and zip it into build/package/. With --with-spike, also package the P1 output
# spike and its scripts for the hardware checks in #1 (see docs/church-visit-checklist.md).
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

# Fails if anything in the bundle still loads from the build machine, or needs an @rpath library
# the bundle doesn't have.
check_self_contained() {
    local bundle=$1 f dep bad=()
    for f in $(find "$bundle/Contents" -type f \( -perm -u+x -o -name '*.dylib' \)); do
        file -b "$f" | grep -q Mach-O || continue
        for dep in $(otool -L "$f" | tail -n +2 | awk '{print $1}'); do
            case $dep in
                /opt/homebrew/*|/usr/local/*) bad+=("$f: $dep") ;;
                @rpath/*) [[ -e $bundle/Contents/Frameworks/${dep#@rpath/} ]] || bad+=("$f: $dep") ;;
            esac
        done
    done
    if (( ${#bad} )); then
        echo "not self-contained:" >&2
        printf '  %s\n' "${bad[@]:0:20}" >&2
        exit 1
    fi
}

# macdeployqt also copies every plugin Qt has (3D, timeline, virtual keyboard, PDF), without the
# libraries some of them need. Nothing here imports those, so a plugin that needs a library the
# bundle lacks is removed, with the Resources/qml symlinks that pointed at it.
prune_unresolved_plugins() {
    local bundle=$1 f dep
    for f in $(find "$bundle/Contents/PlugIns" -name '*.dylib'); do
        for dep in $(otool -L "$f" | tail -n +2 | awk '{print $1}' | grep '^@rpath/'); do
            if [[ ! -e $bundle/Contents/Frameworks/${dep#@rpath/} ]]; then
                rm -f "$f"
                break
            fi
        done
    done
    find "$bundle/Contents/Resources/qml" -type l ! -exec test -e {} \; -delete
}

# macdeployqt copies Qt's frameworks, plugins and the QML modules the app imports into the bundle.
# Copying breaks the build's signatures, and arm64 code won't run unsigned, so the bundle is
# signed again (ad hoc).
deploy() {
    local bundle=$1 qmldir=$2
    "$qtbin/macdeployqt" "$bundle" -qmldir="$qmldir" -libpath=/opt/homebrew/opt/qt/lib 2>&1 \
        | grep -vE 'Cannot resolve rpath|^ERROR:  using' || true
    prune_unresolved_plugins "$bundle"
    codesign --force --deep --sign - "$bundle"
    codesign --verify --deep --strict "$bundle"
    check_self_contained "$bundle"
}

echo "== Visualis $version ($rev)"
cmake --preset release > /dev/null
cmake --build --preset release --target Visualis
rm -rf "$out/$name/Visualis.app"
cp -R build/release/app/Visualis.app "$out/$name/"
deploy "$out/$name/Visualis.app" app/qml

if (( with_spike )); then
    echo "== P1 output spike"
    spike=spikes/output
    cmake -S $spike -B build/spike-output -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=/opt/homebrew/opt/qt > /dev/null
    cmake --build build/spike-output
    kit="$out/$name/p1-spike"
    mkdir -p "$kit/build"
    cp -R build/spike-output/visualis-output-spike.app "$kit/build/"
    cp build/spike-output/virtual-display "$kit/build/"
    # The scripts run from this folder and read tests/*.txt (the scripted runs) beside it.
    cp -R $spike/scripts $spike/tests $spike/README.md "$kit/"
    mkdir -p "$kit/spike-logs"
    deploy "$kit/build/visualis-output-spike.app" $spike/qml
    codesign --force --sign - "$kit/build/virtual-display"
    # The clips are generated (ffmpeg testsrc), never church media; make them here if missing.
    if [[ ! -f $spike/media/4k30-hevc.mp4 ]]; then
        (cd $spike && ./scripts/make-test-media.sh)
    fi
    mkdir -p "$kit/media"
    cp $spike/media/*.mp4 "$kit/media/"
fi

cp docs/church-visit-checklist.md "$out/$name/"
(cd "$out" && rm -f "$name.zip" && ditto -c -k --keepParent "$name" "$name.zip")
echo "== $root/$out/$name.zip ($(du -h "$out/$name.zip" | cut -f1))"
