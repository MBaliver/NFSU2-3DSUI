#!/usr/bin/env bash
# Merge an upstream tag into the branch that is checked out and commit the result.
#   tools/upstream-sync/sync.sh <tag> [report.md]
# Conflicts are resolved by autoresolve.py where it is safe. Whatever it leaves is
# committed with its conflict markers, so the branch can go up as a draft PR.
# Prints the number of files still in conflict (0 = ready to build).
set -euo pipefail
TAG="$1"
REPORT="${2:-upstream-sync-report.md}"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

if git -c merge.conflictStyle=diff3 merge --no-ff --no-commit "$TAG" > /dev/null 2>&1; then
    LEFT=0
    printf '### Conflitos da fusão com `%s`\n\nNenhum conflito.\n' "$TAG" > "$REPORT"
else
    mapfile -d '' -t FILES < <(git diff --name-only --diff-filter=U -z)
    LEFT=$(python3 -I "$HERE/autoresolve.py" --tag "$TAG" --report "$REPORT" -- "${FILES[@]}")
fi

MSG="Merge upstream $TAG (Octoblimp/NFSU2-3DS)"
if [[ "$LEFT" != 0 ]]; then
    git add -u
    MSG="$MSG -- $LEFT file(s) still in conflict"
fi
git commit -q --no-verify -m "$MSG"
echo "$LEFT"
