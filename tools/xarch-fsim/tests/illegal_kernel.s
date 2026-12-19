# 非法 32 位指令应触发 guest trap（cause=2），而不是终止 xarch-fsim。
    .text
    .globl _start
_start:
    la t0, handler
    csrw mtvec, t0
    .half 0x0012
    .word 0xffffffff
    # 若未触发 trap，输出 'N'
    li t0, 0x10000000
    li t1, 78
    sb t1, 0(t0)
    li t0, 0x10002000
    sw zero, 0(t0)

    .balign 4
handler:
    li t0, 0x10000000
    li t1, 73                 # 'I'
    sb t1, 0(t0)
    li t1, 10
    sb t1, 0(t0)
    li t0, 0x10002000
    sw zero, 0(t0)
