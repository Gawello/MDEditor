#!/bin/sh
# Refreshes translations/*.ts from the sources (lupdate) and compiles them to .qm (lrelease), which are committed
# and built in as Qt resources, so building MDEditor needs no Qt Linguist tools.
# LUPDATE / LRELEASE override the tools' paths (default: from PATH, then Qt's bin folder).
set -e
cd "$(dirname "$0")/.."
find_tool() {
    command -v "$1" 2>/dev/null || { [ -x "/usr/lib/qt6/bin/$1" ] && echo "/usr/lib/qt6/bin/$1"; } || {
        echo "$1 not found: set ${2}" >&2; exit 1; }
}
LUPDATE=${LUPDATE:-$(find_tool lupdate LUPDATE)}
LRELEASE=${LRELEASE:-$(find_tool lrelease LRELEASE)}
for ts in translations/mdeditor_*.ts; do
    case "$ts" in
        *_en.ts) only=-pluralonly ;; # English: just the singular and plural of "%n word(s)" texts
        *) only= ;;
    esac
    "$LUPDATE" -silent -locations none -no-obsolete $only src -ts "$ts"
    "$LRELEASE" -silent "$ts" -qm "${ts%.ts}.qm"
done
