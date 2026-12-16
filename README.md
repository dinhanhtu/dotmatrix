# dotmatrix

Animated dot-matrix backdrops for the terminal — a modern take on `cmatrix`.
A fine grid of dots is lit by one of thirteen slow animations: classic (aurora,
ripple, rain, plasma, stars, radar), natural (embers, snow, fireflies, waves) and
music-reactive (equalizer, pulse, scope). It picks one at random and cross-fades to
another every 30 seconds. One C file per concern, no dependencies beyond libc and libm.

![dotmatrix cycling through aurora, snow, fireflies, waves and pulse, with a click ring](assets/demo.gif)

```
dotmatrix -s            # screensaver: any key exits, like cmatrix -s
dotmatrix               # interactive: keys pick styles, clicks send rings
dotmatrix -S rain -t green
dotmatrix --once --size 60x16 --style plasma --at 5 --colors none
```

## Install

Prebuilt binaries for Linux (x86_64, aarch64; static), macOS (universal) and
Windows (x86_64) are attached to each
[release](https://github.com/dinhanhtu/dotmatrix/releases), with `SHA256SUMS`.
Windows needs Windows 10 1809 or later and a terminal with virtual-terminal
support (Windows Terminal, or the console host). Unpack and run `dotmatrix`.

From source:

```
git clone https://github.com/dinhanhtu/dotmatrix && cd dotmatrix
make && sudo make install          # PREFIX=/usr/local by default
```

On Windows, build with MSYS2 MinGW (`make`), or cross-compile with
`make TARGET_OS=windows CC=x86_64-w64-mingw32-gcc`.

With Nix: `nix run github:dinhanhtu/dotmatrix -- -s`, or add it as a flake input and
use `inputs.dotmatrix.packages.${system}.default` or `overlays.default`.

## Use as a tmux lock screen

```tmux
set -g lock-command "dotmatrix -s"
set -g lock-after-time 300
```

## Options

| Option | Meaning |
|---|---|
| `-s`, `--screensaver` | exit on any key |
| `-S`, `--style STYLE` | a name from `--list` (e.g. `snow`, `equalizer`), `1`-`13`, or `random` (default) |
| `-i`, `--interval SEC` | seconds between style changes, `0` = never (default 30) |
| `-t`, `--theme NAME` | `blue` `red` `green` `violet` `amber` `mono` |
| `-a`, `--accent RRGGBB` / `-d`, `--dim RRGGBB` | custom colours |
| `-f`, `--fps N` | 1–120 (default 15) |
| `-v`, `--speed X` | speed multiplier |
| `-c`, `--colors MODE` | `auto` `true` `256` `none` |
| `--dots SIZE` | `small` (default) or `large` dot glyphs |
| `--sound` | enable sound effects on keys and clicks |
| `--audio` | react to speaker audio output (music, meetings); drives `equalizer`, `pulse` and `scope`, and adds a ring on each beat |
| `--once [--at SEC] [--size CxR]` | print one frame to stdout |
| `-l`, `--list`, `-V`, `-h` | list, version, help |

Interactive keys (without `-s`): `q`/Esc quit · space/`n` next · `N`/`b` previous ·
`1`–`9` pick (`n`/`N` reach the rest) · `r` auto-rotate · `t`/`T` theme · `d` dot size · `+`/`-` speed ·
`[`/`]` brightness · `p` pause · `m` sound · `a` audio-reactive · `0` reset · any other key or a left click sends a ring.

The music-reactive styles draw the real spectrum when [cava](https://github.com/karlstav/cava)
is installed (bass on the left, treble on the right). Without cava they follow only
how loud the sound is, not its pitch, and the shapes are synthesised from the level.
Without `--audio` they idle with a slow breathing motion. Nothing needs configuring:
dotmatrix uses cava if it finds it on your `PATH`, and runs its own small config, so
your `~/.config/cava` is not used.

## Resource use

Measured on Linux (0.3.2; the styles added in 0.4.0 cost 0.2–0.8 ms per frame, in the same range) in a 190×56 terminal at the default 15 fps, on a busy
16-core machine (so treat them as upper bounds):

| | |
|---|---|
| CPU | 3–5% of one core per style (plasma and waves are the heaviest); about 2% in a calm live session |
| Memory | about 3 MB resident, one thread, ~54 KB binary |
| Terminal output | 200–1200 KB/s depending on style; only changed cells are redrawn |

Cost scales with the number of cells and with `--fps`, and your terminal emulator
spends CPU parsing the output too. `--audio` adds a small `cava` (or `pw-cat`/`parec`) child on
Linux and macOS. Lower `--fps` on slow machines or over SSH.

## Development

```
make check          # unit tests (render, rings, output diffing, input) + CLI tests
```

`--once` renders a deterministic frame, which is what the CLI tests use.
The styles are a terminal port of a greetd login-screen shader (`backdrop.frag`
in the author's NixOS config); the maths is the same, the code is separate.

## AI disclosure

This project was built with AI coding assistants (Anthropic's Claude, run through a
coding agent) working under the maintainer's direction. The code, tests and docs were
largely AI-written; the unit tests, CLI tests and the CI builds on Linux, macOS and
Windows are the check on that, and bug reports are welcome.

## License

[PolyForm Noncommercial 1.0.0](LICENSE) © 2026 dinhanhtu. Free for personal and
other noncommercial use (hobby, study, research, charities, schools). Commercial
use is not permitted. This is source-available, not an open-source licence.

Releases up to and including v0.3.2 were published under the MIT licence and stay
MIT for anyone who already has them; changes from the next release on are
PolyForm Noncommercial.
