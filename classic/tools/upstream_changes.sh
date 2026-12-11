#!/bin/sh
# The upstream EO Verity files the classic client depends on that changed since the commit it matches.
#
#   sh classic/tools/upstream_changes.sh [UPSTREAM_REF]      (default: upstream/main; run `git fetch upstream` first)
#
# classic/TRANSLATED_FROM holds the eo-verity commit the classic client was last brought in line with. This lists
# every file under client/, compat/ and platform/ that differs between that commit and UPSTREAM_REF, with git's
# status letter (A added, M modified, D deleted, R renamed), and the commits that touched them. Each one is to be
# checked against the classic build (and its DEVIATIONS.md entries); then TRANSLATED_FROM moves to UPSTREAM_REF.
set -eu
cd "$(git rev-parse --show-toplevel)"
base=$(cut -d' ' -f1 classic/TRANSLATED_FROM)
ref=${1:-upstream/main}
if ! git cat-file -e "$ref^{commit}" 2>/dev/null; then
    echo "unknown ref $ref: run git fetch upstream first" >&2
    exit 1
fi
echo "classic/TRANSLATED_FROM: $base"
echo "compared with: $ref ($(git rev-parse --short "$ref"))"
echo
echo "files changed:"
git diff --name-status "$base" "$ref" -- client compat platform | sed 's/^/  /'
echo
echo "commits:"
git log --oneline "$base..$ref" -- client compat platform | sed 's/^/  /'
