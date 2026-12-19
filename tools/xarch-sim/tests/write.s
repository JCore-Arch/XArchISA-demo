    .text
    .globl _start
_start:
    fac(0x0012) li a0, 1
    fac(0x0012) la a1, msg
    fac(0x0012) li a2, 5
    fac(0x0012) li a7, 64
    fac(0x0012) ecall
    fac(0x0012) li a0, 0
    fac(0x0012) li a7, 93
    fac(0x0012) ecall
    .data
msg:
    .asciz "hello"
