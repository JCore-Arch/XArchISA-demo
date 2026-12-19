    .text
    .globl _start
_start:
    .half 0x0012        # xarch 前缀
    .half 0x451d        # c.li a0, 7
    li a7, 93           # 汇编器自动加 0x0012 前缀
    ecall
