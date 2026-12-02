set shell := ["bash", "-euo", "pipefail", "-c"]

# List available recipes
default:
    @just --list

# Build dotmatrix
build:
    make

# Run unit and CLI tests
check:
    make check

# Alias for check
test: check

# Build and run dotmatrix with optional arguments
run *args: build
    ./dotmatrix {{args}}

# Run in screensaver mode
screensaver *args: build
    ./dotmatrix -s {{args}}

# Render a single deterministic frame to stdout
once *args: build
    ./dotmatrix --once {{args}}

# Build and test with AddressSanitizer and UndefinedBehaviorSanitizer
asan:
    make clean
    make CFLAGS="-g -O1 -std=c11 -Wall -Wextra -Wpedantic -fsanitize=address,undefined -fno-omit-frame-pointer" LDFLAGS="-fsanitize=address,undefined" check

# Cross-compile for Windows (requires mingw-w64)
win:
    make TARGET_OS=windows CC=x86_64-w64-mingw32-gcc

# Install binary and manpage
install prefix="/usr/local": build
    make PREFIX="{{prefix}}" install

# Remove build artifacts
clean:
    make clean

# Build with Nix flake
nix-build:
    nix build

# Run Nix flake checks
nix-check:
    nix flake check

# Run via Nix flake
nix-run *args:
    nix run . -- {{args}}
