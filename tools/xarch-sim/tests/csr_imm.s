    .text
    .globl _start
_start:
    csrrwi t0, mscratch, 3   # mscratch = 3, t0 = 0
    csrrsi t1, mscratch, 4   # mscratch = 7, t1 = 3
    csrrci t2, mscratch, 1   # mscratch = 6, t2 = 7
    csrr a0, mscratch        # a0 = 6
    li a7, 93
    ecall
