    .text
    .globl _start
_start:
    c.li a0, 5
.Lloop:
    c.addi a0, -1
    c.bnez a0, .Lloop   # 无前缀：目标偏移 -2 字节
    c.li a0, 7
    li a7, 93
    ecall
