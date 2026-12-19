# CSR 立即数形式：csrrwi/csrrsi/csrrci 语义检查（输出 C）。
    .text
    .globl _start
_start:
    csrrwi t0, mscratch, 3   # mscratch = 3
    csrrsi t1, mscratch, 4   # mscratch = 7
    csrrci t2, mscratch, 1   # mscratch = 6
    csrr a1, mscratch        # a1 = 6
    li t0, 6
    bne a1, t0, .Lbad
    li t0, 0x10000000
    li t1, 67                # 'C'
    sb t1, 0(t0)
    li t1, 10
    sb t1, 0(t0)
    li t0, 0x10002000
    sw zero, 0(t0)
.Lbad:
    li t0, 0x10000000
    li t1, 78                # 'N'
    sb t1, 0(t0)
    li t1, 10
    sb t1, 0(t0)
    li t0, 0x10002000
    sw zero, 0(t0)
