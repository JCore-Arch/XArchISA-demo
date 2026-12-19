    .text
    .globl _start
_start:
    .half 0x451d        # c.li a0, 7
    .half 0x0001        # c.nop
    li a7, 93
    ecall
