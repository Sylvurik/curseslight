# mcsm - Minecraft Server Manager
#
#   make                  compile ./mcsm
#   make install          installe dans /usr/local/bin (PREFIX=... pour changer)
#   make install-user     installe dans ~/.local/bin (sans sudo)
#   make test             tests automatiques (faux serveur Minecraft en Java)
#   make test-network     tests avec Modrinth, Fabric, NeoForge et de vrais serveurs

PREFIX  ?= /usr/local
CC      ?= cc
CFLAGS  ?= -O2 -g
CFLAGS  += -std=c11 -Wall -Wextra -Wno-unused-parameter -Wno-format-truncation
PKG     ?= pkg-config

NCURSES_CFLAGS := $(shell $(PKG) --cflags ncursesw 2>/dev/null)
NCURSES_LIBS   := $(shell $(PKG) --libs ncursesw 2>/dev/null || echo -lncursesw)
CURL_CFLAGS    := $(shell $(PKG) --cflags libcurl 2>/dev/null)
CURL_LIBS      := $(shell $(PKG) --libs libcurl 2>/dev/null || echo -lcurl)
ZLIB_LIBS      := $(shell $(PKG) --libs zlib 2>/dev/null || echo -lz)

SRC := $(wildcard src/*.c) third_party/cJSON.c
OBJ := $(patsubst %.c,build/%.o,$(SRC))
DEP := $(OBJ:.o=.d)

all: mcsm

mcsm: $(OBJ)
	$(CC) $(LDFLAGS) -o $@ $(OBJ) $(NCURSES_LIBS) $(CURL_LIBS) $(ZLIB_LIBS) -lpthread

build/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(NCURSES_CFLAGS) $(CURL_CFLAGS) -MMD -MP -c $< -o $@

# cJSON est du code tiers : pas d'avertissements supplémentaires
build/third_party/cJSON.o: CFLAGS += -w

install: mcsm
	install -d $(DESTDIR)$(PREFIX)/bin
	install -m 755 mcsm $(DESTDIR)$(PREFIX)/bin/mcsm

install-user: mcsm
	install -d $(HOME)/.local/bin
	install -m 755 mcsm $(HOME)/.local/bin/mcsm

uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/mcsm

LIB_OBJ := $(filter-out build/src/main.o build/src/tui.o build/src/ui.o,$(OBJ))

tests/build/unit_tests: tests/unit_tests.c $(LIB_OBJ)
	@mkdir -p tests/build
	$(CC) $(CFLAGS) $(NCURSES_CFLAGS) $(CURL_CFLAGS) -o $@ $< $(LIB_OBJ) $(CURL_LIBS) $(ZLIB_LIBS) -lpthread

test: mcsm tests/build/unit_tests
	./tests/build/unit_tests
	./tests/run_tests.sh
	./tests/firewall_test.sh

# Tests avec les vrais services (Internet, Java 21, quelques Go de RAM)
test-network: mcsm
	./tests/network_test.sh

clean:
	rm -rf build mcsm tests/build

.PHONY: all install install-user uninstall test test-network clean

-include $(DEP)
