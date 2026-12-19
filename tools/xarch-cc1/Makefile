# SPDX-License-Identifier: BSD-3-Clause
CC      ?= cc
CFLAGS  ?= -std=c17 -O2 -Wall -Wextra -pedantic -Werror
BIN     := ../bin
TARGET  := $(BIN)/xarch-cc1
LINK    := xarch-cc1

all: $(TARGET) $(LINK)

$(TARGET): xarch_cc1.c $(wildcard ../common/*.h)
	@mkdir -p $(BIN)
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ $<

# 工具目录下保留指向 ../bin 的符号链接
$(LINK): $(TARGET)
	ln -sf ../bin/$(LINK) $(LINK)

test: all
	./tests/run.sh

clean:
	rm -f $(TARGET) $(LINK)

.PHONY: all test clean
