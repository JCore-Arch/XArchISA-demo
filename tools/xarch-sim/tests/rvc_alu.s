    .text
    .globl _start
_start:
    c.li a0, 7
    c.li a1, 1
    c.add a0, a1        # 8：CA 目标 rd' 位于 bits 9:7
    c.slli a0, 3        # 64
    c.srli a0, 1        # 32：CB 目标 rd' 位于 bits 9:7
    c.addi a0, -16      # 16
    c.addi a0, -9       # 7
    c.andi a0, 7        # 7
    c.li a2, 3
    c.sub a0, a2        # 4
    c.li a3, 5
    c.add a3, a0        # 9
    c.mv a0, a3
    li a7, 93
    ecall
