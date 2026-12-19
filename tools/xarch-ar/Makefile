# SPDX-License-Identifier: BSD-3-Clause
CC      ?= cc
CFLAGS  ?= -std=c17 -O2 -Wall -Wextra -pedantic -Werror
BIN     := ../bin
TARGET  := $(BIN)/xarch-ar
LINK    := xarch-ar

all: $(TARGET) $(LINK)

$(TARGET): xarch_ar.c $(wildcard ../common/*.h)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) -o $@ $<

# 工具目录下保留指向 ../bin 的符号链接
$(LINK): $(TARGET)
	ln -sf ../bin/$(LINK) $(LINK)

test: all
	./tests/run.sh

clean:
	rm -f $(TARGET) $(LINK) tests/*.o tests/*.a tests/*.out tests/*.err tests/*.exe tests/*.txt tests/t_*.s
	rm -rf tests/extract

.PHONY: all test clean
