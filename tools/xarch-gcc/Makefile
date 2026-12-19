# SPDX-License-Identifier: BSD-3-Clause
CC      ?= cc
CFLAGS  ?= -std=c17 -O2 -Wall -Wextra -pedantic -Werror
BIN     := ../bin
TARGET  := $(BIN)/xarch-gcc
LINK    := xarch-gcc
AS      := ../xarch-as/xarch-as
CRT_OBJS := crt/Scrt1.o crt/crti.o crt/crtbeginS.o crt/crtendS.o crt/crtn.o

all: $(TARGET) $(LINK) $(CRT_OBJS)

$(TARGET): xarch_gcc.c $(wildcard ../common/*.h)
	@mkdir -p $(BIN)
	$(CC) $(CFLAGS) -o $@ $<

# 工具目录下保留指向 ../bin 的符号链接
$(LINK): $(TARGET)
	ln -sf ../bin/$(LINK) $(LINK)

$(AS):
	$(MAKE) -C ../xarch-as

crt/%.o: crt/%.s $(AS)
	$(AS) $< -o $@

test: all
	./tests/run.sh

clean:
	rm -f $(TARGET) $(LINK) runtime/*.o crt/*.o tests/*.o tests/*.exe tests/*.i tests/*.txt tests/*.err tests/*.syms tests/*.data tests/*.a tests/t_*.s tests/t_x17.log tests/libc_crt.s tests/t_hello_g.info tests/t_hello_g.line tests/t_hello_g.od tests/t_complex_g.info tests/t_cu.info
	rm -f tests/t_align.dis tests/dep_custom.d tests/dep_main.d tests/t_return.lang tests/t_complex_g.line tests/v.out tests/forced.h tests/t_align.c tests/t_atexit.c tests/t_bigframe.c tests/t_ctor_clobber.c tests/t_forced.c tests/t_multi_dup.c tests/t_multi_unused.c tests/t_no_newline.c tests/t_ptr_comma.c tests/t_startmain.c tests/t_stat.c tests/t_wp.c tests/this_is_a_very_long_object_name.o
	rm -rf tests/extract

.PHONY: all test clean
