CC ?= cc
CXX ?= c++
PYTHON ?= python3
WARN = -Wall -Wextra -Wpedantic -Wconversion -Werror
OPT ?= -O2
BIN ?= build
SAN = -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer -no-pie

.PHONY: all test bench sanitize clean
all: $(BIN)/check

$(BIN):
	mkdir -p $@
$(BIN)/unigram.o: c/unigram.c c/unigram.h | $(BIN)
	$(CC) $(WARN) $(OPT) -std=c11 -c $< -o $@
$(BIN)/check: tests/check.cpp cpp/unigram.hpp c/unigram.h $(BIN)/unigram.o
	$(CXX) $(WARN) $(OPT) -std=c++17 $< $(BIN)/unigram.o -o $@

test: all
	$(PYTHON) -B tests/check.py $(BIN)
bench: all
	$(PYTHON) -B tests/check.py $(BIN) --bench
sanitize:
	$(MAKE) BIN=build-san OPT="$(SAN)" test
clean:
	$(RM) build/check build/unigram.o build-san/check build-san/unigram.o
