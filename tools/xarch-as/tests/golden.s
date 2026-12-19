# 黄金字节测试：前缀 + 指令编码
    .text
    .globl _start
_start:
    fac(0x12) addi a0, a1, 1
    fac(0x0012) addi a0, a0, 1
    fac(0x0012) li a1, 42
    fac(0x0012) nop
    fac(0x0012) ret
