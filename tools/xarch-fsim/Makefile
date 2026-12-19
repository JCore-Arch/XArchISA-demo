# SPDX-License-Identifier: BSD-3-Clause
CC      ?= cc
CFLAGS  ?= -std=c17 -O2 -Wall -Wextra -pedantic -Werror
# include 路径属于编译规则的一部分，不能依赖可被 `make CFLAGS=...` 覆盖的变量。
BIN     := ../bin
TARGET  := $(BIN)/xarch-fsim
LINK    := xarch-fsim

all: $(TARGET) $(LINK)

$(TARGET): xarch_fsim.c $(wildcard ../common/*.h)
	@mkdir -p $(BIN)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I../common -o $@ $<

$(LINK): $(TARGET)
	ln -sf ../bin/$(LINK) $(LINK)

test: all
	./tests/run.sh

clean:
	rm -f $(TARGET) $(LINK) tests/*.elf tests/*.o tests/*.log tests/*.err tests/*.out
	rm -rf tests/oslog-auto

.PHONY: all test clean
