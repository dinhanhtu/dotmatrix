# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
CC      ?= cc
CFLAGS  ?= -O2
CFLAGS  += -std=c11 -Wall -Wextra -Wpedantic
LDLIBS  += -lm
PREFIX  ?= /usr/local

# Windows (native MSYS2/MinGW, or cross: make TARGET_OS=windows CC=...).
ifeq ($(OS),Windows_NT)
TARGET_OS ?= windows
endif
ifeq ($(TARGET_OS),windows)
TERM_SRC = src/term_win.c
EXE      = .exe
LDLIBS  += -lwinmm -lole32 -luuid
else
TERM_SRC = src/term.c
EXE      =
endif

SRC  = src/main.c src/styles.c src/fx_nature.c src/fx_music.c src/render.c src/input.c src/sound.c src/audio.c src/cava.c $(TERM_SRC)
LIB  = src/styles.c src/fx_nature.c src/fx_music.c src/render.c src/input.c src/sound.c src/audio.c src/cava.c

all: dotmatrix$(EXE)

dotmatrix$(EXE): $(SRC) src/dotmatrix.h src/fx.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(SRC) $(LDLIBS)

tests/test$(EXE): tests/test.c $(LIB) src/dotmatrix.h src/fx.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ tests/test.c $(LIB) $(LDLIBS)

check: tests/test$(EXE) dotmatrix$(EXE)
	./tests/test$(EXE)
	./tests/cli.sh ./dotmatrix$(EXE)

install: dotmatrix$(EXE)
	install -Dm755 dotmatrix$(EXE) $(DESTDIR)$(PREFIX)/bin/dotmatrix
	install -Dm644 man/dotmatrix.1 $(DESTDIR)$(PREFIX)/share/man/man1/dotmatrix.1

clean:
	rm -f dotmatrix dotmatrix.exe tests/test tests/test.exe *.pdb tests/*.pdb

.PHONY: all check install clean
