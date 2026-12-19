# 非法 RVC（c.addi4spn 零立即数）应触发 guest trap（cause=2）。
    .text
    .globl _start
_start:
    la t0, handler
    csrw mtvec, t0
    .half 0x0012
    .half 0x0000              # 非法 RVC：c.addi4spn 立即数为 0
    # 若未触发 trap，输出 'N'
    li t0, 0x10000000
    li t1, 78
    sb t1, 0(t0)
    li t0, 0x10002000
    sw zero, 0(t0)

    .balign 4
handler:
    li t0, 0x10000000
    li t1, 82                 # 'R'
    sb t1, 0(t0)
    li t1, 10
    sb t1, 0(t0)
    li t0, 0x10002000
    sw zero, 0(t0)
