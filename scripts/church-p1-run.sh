#!/bin/zsh
# The P1 output spike on the church's real displays (#1). package-mac.sh --with-spike copies this
# into the kit as p1-spike/run.sh. Unlike spikes/output/scripts/run-*.sh, it makes no virtual
# displays: the outputs go to the projector and stage screen chosen in setup.
#
#   ./run.sh setup               open the spike; pick the audience and stage displays in its
#                                operator window, then quit it. The choice is kept for the runs,
#                                and each real display's identity is printed.
#   ./run.sh <clip> <seconds>    play media/<clip> behind lyrics that change every 2 s, on those
#                                displays, for <seconds>, then quit and summarize. Pull cables,
#                                sleep the Mac and film the screens while it runs.
set -euo pipefail
cd "${0:A:h}"
app=./visualis-output-spike.app/Contents/MacOS/visualis-output-spike
settings=spike-logs/settings
stamp=$(date +%Y%m%d-%H%M%S)

# The display name setup saved for an output (the spike's QSettings INI, [assign] group; a value
# is the name followed by ||key details), or nothing.
saved_display() {
    local ini
    ini=$(grep -rlsE '^\[assign\]' "$settings" | head -1) || true
    [[ -n $ini ]] || return 0
    sed -nE "s/^$1=([^|]+).*/\1/p" "$ini" | head -1
}

# True when setup saved two different displays for audience and stage.
assigned() {
    local a s
    a=$(saved_display audience) s=$(saved_display stage)
    [[ -n $a && -n $s && $a != "$s" ]]
}

case ${1:-} in
setup)
    log_dir=spike-logs/setup-$stamp
    mkdir -p "$log_dir" "$settings"
    echo "Pick the projector for audience and the stage screen for stage in the Displays box, then quit (Cmd-Q)."
    rc=0
    "$app" --video media/1080p30-h264.mp4 --stage-video --backend darwin \
        --log-dir "$log_dir" --settings-dir "$settings" > "$log_dir/app.out" 2>&1 || rc=$?
    echo "Displays this Mac reported (copy these into the results):"
    grep -h 'display present:' "$log_dir"/events.log 2> /dev/null | sort -u || echo "  (none logged; see $log_dir/app.out)"
    (( rc == 0 )) || { echo "the spike exited with $rc; see $log_dir/app.out" >&2; exit $rc; }
    assigned || { echo "audience and stage weren't saved on two different displays; run setup again" >&2; exit 1; }
    echo "Saved: audience and stage displays."
    ;;
*.mp4|*.mov)
    clip=media/$1 seconds=${2:?how many seconds}
    [[ -f $clip ]] || { echo "no such clip: $clip" >&2; exit 2; }
    assigned || { echo "run ./run.sh setup first to pick the displays" >&2; exit 2; }
    log_dir=spike-logs/real-${1%.*}-${seconds}s-$stamp
    mkdir -p "$log_dir/placement"
    # The spike carries on past a failed check, so check the displays in a short run first rather
    # than find out after two hours.
    placement="wait-for placement.audience has on $(saved_display audience) 10000
wait-for placement.stage has on $(saved_display stage) 10000"
    print -r -- "$placement" > "$log_dir/placement/script.txt"
    if ! "$app" --video "$clip" --stage-video --backend darwin --script "$log_dir/placement/script.txt" \
        --log-dir "$log_dir/placement" --settings-dir "$settings" > "$log_dir/placement/app.out" 2>&1; then
        grep -h 'FAIL' "$log_dir/placement/app.out" >&2 || true
        echo "the outputs aren't on the displays chosen in setup; check the cables, or run ./run.sh setup again" >&2
        exit 1
    fi
    cat > "$log_dir/script.txt" <<EOF
$placement
wait-for video-status ~ playing 10000
mark measuring
wait $((seconds * 1000))
EOF
    echo "Running $clip for $seconds s; logs in $log_dir"
    caffeinate -dimsu -w $$ &
    rc=0
    "$app" --video "$clip" --stage-video --backend darwin --auto-advance 2 --script "$log_dir/script.txt" \
        --log-dir "$log_dir" --settings-dir "$settings" > "$log_dir/app.out" 2>&1 || rc=$?
    # summarize.py needs python3. Without the developer tools, /usr/bin/python3 is only a stub that
    # opens an install dialog, so skip it then; the logs can be summarized at home.
    py=$(command -v python3 || true)
    if [[ -n $py && ( $py != /usr/bin/python3 || -n $(xcode-select -p 2> /dev/null) ) ]]; then
        python3 summarize.py "$log_dir" || true
    else
        echo "No python3 here: summarize at home with spikes/output/scripts/summarize.py $log_dir"
    fi
    exit $rc
    ;;
*)
    sed -n 2,11p "$0" | sed 's/^# \{0,1\}//'
    exit 2
    ;;
esac
