CC      ?= gcc
CFLAGS  ?= -std=c11 -O2 -Wall -Wextra -Wpedantic -Wshadow
PG_INC  := $(shell pg_config --includedir)
PG_LIB  := $(shell pg_config --libdir)
CPPFLAGS += -I$(PG_INC)
LDFLAGS  += -L$(PG_LIB)
LDLIBS   += -lpq

SRC := $(wildcard src/*.c)
OBJ := $(SRC:src/%.c=build/%.o)
BIN := build/pgcheck

.PHONY: all clean test install
all: $(BIN)

$(BIN): $(OBJ)
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)

build/%.o: src/%.c $(wildcard src/*.h) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

build:
	mkdir -p build

test: $(BIN)
	./tests/run_tests.sh

install: $(BIN)
	install -D -m 0755 $(BIN) $(DESTDIR)/usr/local/bin/pgcheck

clean:
	rm -rf build
