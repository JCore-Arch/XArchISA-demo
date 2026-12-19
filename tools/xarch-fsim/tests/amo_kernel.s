# A 扩展：amoadd/amoswap/lr/sc（成功 + 失败）输出 A。
    .data
    .align 3
val:
    .quad 5
    .text
    .globl _start
_start:
    la t0, val
    li t1, 3
    amoadd.d t2, t1, (t0)     # val=8, t2=5
    amoswap.d t3, t1, (t0)    # val=3, t3=8
    lr.d t4, (t0)             # t4=3, reserve
    addi t5, t4, 1
    sc.d t6, t5, (t0)         # success 0, val=4
    li t1, 9
    sd t1, 0(t0)              # val=9, clears reservation
    li t1, 7
    sc.d t6, t1, (t0)         # fail 1, val stays 9
    ld a0, 0(t0)              # 9
    add a0, a0, t6            # 10
    li t0, 10
    bne a0, t0, .Lbad
    li t0, 0x10000000
    li t1, 65                 # 'A'
    sb t1, 0(t0)
    li t1, 10
    sb t1, 0(t0)
    li t0, 0x10002000
    sw zero, 0(t0)
.Lbad:
    li t0, 0x10000000
    li t1, 78                 # 'N'
    sb t1, 0(t0)
    li t1, 10
    sb t1, 0(t0)
    li t0, 0x10002000
    sw zero, 0(t0)
