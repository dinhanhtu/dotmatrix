# SPDX-License-Identifier: MIT
CC      ?= cc
CFLAGS  ?= -O2
CFLAGS  += -std=c11 -Wall -Wextra -Wpedantic
LDLIBS  += -lm
PREFIX  ?= /usr/local

SRC  = src/main.c src/styles.c src/render.c src/input.c src/term.c
LIB  = src/styles.c src/render.c src/input.c

all: dotmatrix

dotmatrix: $(SRC) src/dotmatrix.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(SRC) $(LDLIBS)

tests/test: tests/test.c $(LIB) src/dotmatrix.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ tests/test.c $(LIB) $(LDLIBS)

check: tests/test dotmatrix
	./tests/test
	./tests/cli.sh ./dotmatrix

install: dotmatrix
	install -Dm755 dotmatrix $(DESTDIR)$(PREFIX)/bin/dotmatrix
	install -Dm644 man/dotmatrix.1 $(DESTDIR)$(PREFIX)/share/man/man1/dotmatrix.1

clean:
	rm -f dotmatrix tests/test

.PHONY: all check install clean
