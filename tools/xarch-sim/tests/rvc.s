    .text
    .globl _start
_start:
    c.li a0, 7          # P1-RV 无前缀模式下为 2 字节
    c.nop
    li a7, 93           # exit
    ecall
