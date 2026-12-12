#!/usr/bin/env bash
# Delete old native build folders (work/pass-*-m2-01516, ~250 MB each) so the
# shared disk does not fill up. Run by tools/m1_mac_build.sh after a good build.
#
# A pass folder is deleted only if ALL of these hold:
#  - it is not the build that just finished (KEEP_PASS) and not among the
#    newest $KEEP pass folders;
#  - it has not been modified for $PRUNE_HOURS hours;
#  - no running process mentions its name in its command line or environment
#    (azahar_run.sh gets PASS=<name> from its environment), the Azahar run lock
#    does not, and the shared run log has not named it in the last $PRUNE_HOURS h.
# PRUNE=0 turns it off; DRY=1 only prints what it would delete.
set -euo pipefail

PROJECT="${PROJECT:-$HOME/.codex/.chatgpt-projects/g-p-6a7e25b6218c8191abf8733e250834ca}"
WORK="${WORK:-$PROJECT/work}"
KEEP="${KEEP:-4}"
PRUNE_HOURS="${PRUNE_HOURS:-12}"
KEEP_PASS="${KEEP_PASS:-}"
LOCK="${LOCK:-$HOME/Library/Application Support/Azahar/sdmc/3ds/.legends3ds_run.lock}"
NOTES="${NOTES:-$HOME/Library/Application Support/Claude/side-session-notes/local_eacea414-6259-4158-b2aa-efacb210c6dc/azahar_runs.md}"

[ "${PRUNE:-1}" = "0" ] && exit 0
[ -d "$WORK" ] || exit 0

now=$(date +%s)
since=$(date -r $((now - PRUNE_HOURS * 3600)) '+%F %H:%M')
# ps -E adds each process's environment (macOS); run-log lines start "YYYY-MM-DD HH:MM".
in_use="$(ps -axEww -o args= 2>/dev/null || true
          cat "$LOCK"/* 2>/dev/null || true
          awk -v s="$since" 'substr($0,1,16) >= s' "$NOTES" 2>/dev/null || true)"
n=0
# Newest first, by modification time.
for d in $(ls -1td "$WORK"/pass-*-m2-01516 2>/dev/null); do
    n=$((n + 1))
    name=$(basename "$d")
    [ "$n" -le "$KEEP" ] && continue
    [ -n "$KEEP_PASS" ] && [ "$name" = "$(basename "$KEEP_PASS")" ] && continue
    age_h=$(( (now - $(stat -f %m "$d")) / 3600 ))
    [ "$age_h" -lt "$PRUNE_HOURS" ] && continue
    printf '%s' "$in_use" | grep -qF "$name" && continue
    if [ "${DRY:-0}" = "1" ]; then
        echo "would prune $name (${age_h} h old)"
    else
        rm -rf "${d:?}" && echo "pruned $name (${age_h} h old)"
    fi
done
