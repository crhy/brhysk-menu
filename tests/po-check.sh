#!/bin/sh
# Check every translation file with msgfmt --check, so a malformed .po fails
# the build test instead of silently losing a language.
# Usage: po-check.sh <podir>
set -u

podir=${1:?usage: po-check.sh <podir>}

fail=0
for po in "$podir"/*.po; do
    if ! msgfmt --check --output-file=/dev/null "$po"; then
        echo "FAIL: msgfmt --check failed for $po"
        fail=1
    fi
done
exit $fail