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
    li a7, 93
    ecall
