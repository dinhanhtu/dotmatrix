#!/bin/sh
# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
# Command-line behaviour of the built binary. Usage: tests/cli.sh ./dotmatrix
bin=${1:?usage: cli.sh BINARY}
fail=0
ok()  { :; }
bad() { echo "FAIL: $*" >&2; fail=1; }

g1=$(printf '\302\267')         # middle dot
g2=$(printf '\342\210\231')     # bullet operator
g3=$(printf '\342\200\242')     # bullet
g4=$(printf '\342\227\217')     # black circle
# --once prints exactly ROWS lines of COLS cells with no colour codes in plain mode.
for s in aurora ripple rain plasma stars radar embers snow fireflies waves equalizer pulse scope; do
    out=$("$bin" --once --size 40x10 --style "$s" --at 7 --colors none) || bad "$s exited non-zero"
    lines=$(printf '%s\n' "$out" | wc -l)
    [ "$lines" -eq 10 ] || bad "$s: expected 10 lines, got $lines"
    case $out in *"$(printf '\033')"*) bad "$s: escape codes in plain output" ;; esac
    # Each dot glyph is 2-3 bytes in UTF-8; map them to one byte so width is
    # measured in cells whatever the locale.
    longest=$(printf '%s\n' "$out" | sed -e "s/$g1/./g" -e "s/$g2/./g" -e "s/$g3/./g" -e "s/$g4/./g" \
        | awk '{ if (length($0) > m) m = length($0) } END { print m }')
    [ "$longest" -le 40 ] || bad "$s: a row is wider than 40 cells ($longest)"
done

# The same arguments give the same frame.
a=$("$bin" --once --size 40x10 --style rain --at 3 --colors none)
b=$("$bin" --once --size 40x10 --style rain --at 3 --colors none)
[ "$a" = "$b" ] || bad "--once is not deterministic"

# Animation time changes the frame.
c=$("$bin" --once --size 40x10 --style rain --at 4 --colors none)
[ "$a" != "$c" ] || bad "--at does not change the frame"

# Colour modes.
"$bin" --once --size 20x4 --style plasma --at 5 --colors true | grep -q '38;2;' || bad "true colour output"
"$bin" --once --size 20x4 --style plasma --at 5 --colors 256  | grep -q '38;5;' || bad "256 colour output"

# Informational options and errors.
"$bin" --version | grep -q '^dotmatrix ' || bad "--version"
"$bin" --list | grep -q rain || bad "--list"
"$bin" --style nope --once >/dev/null 2>&1 && bad "unknown style accepted"
"$bin" --accent zzzzzz --once >/dev/null 2>&1 && bad "bad accent accepted"
"$bin" --theme nope --once >/dev/null 2>&1 && bad "unknown theme accepted"
"$bin" --fps 0 --once >/dev/null 2>&1 && bad "fps 0 accepted"
"$bin" stray >/dev/null 2>&1 && bad "stray argument accepted"
"$bin" -s </dev/null >/dev/null 2>&1 && bad "live mode ran without a terminal"

[ $fail -eq 0 ] && echo "cli checks passed"
exit $fail
