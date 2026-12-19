# 非法 load 地址应触发 guest trap（cause=5, mtval=地址）。
    .text
    .globl _start
_start:
    la t0, handler
    csrw mtvec, t0
    li t0, 0x40000000
    lw t1, 0(t0)
    # 若未触发 trap，输出 'N'
    li t0, 0x10000000
    li t1, 78
    sb t1, 0(t0)
    li t0, 0x10002000
    sw zero, 0(t0)

    .balign 4
handler:
    li t0, 0x10000000
    li t1, 76                 # 'L'
    sb t1, 0(t0)
    li t1, 10
    sb t1, 0(t0)
    li t0, 0x10002000
    sw zero, 0(t0)
