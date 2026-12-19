# SPDX-License-Identifier: BSD-3-Clause
CC      ?= cc
CFLAGS  ?= -std=c17 -O2 -Wall -Wextra -pedantic -Werror
BIN     := ../bin
TARGET  := $(BIN)/xarch-objdump
LINK    := xarch-objdump

all: $(TARGET) $(LINK)

$(TARGET): xarch_objdump.c $(wildcard ../common/*.h)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) -o $@ $<

# 工具目录下保留指向 ../bin 的符号链接
$(LINK): $(TARGET)
	ln -sf ../bin/$(LINK) $(LINK)

test: all
	./tests/run.sh

clean:
	rm -f $(TARGET) $(LINK) tests/*.o tests/*.exe tests/*.txt tests/*.err

.PHONY: all test clean
