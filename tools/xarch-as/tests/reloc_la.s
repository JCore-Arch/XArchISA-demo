    .text
    .globl _start
_start:
    fac(0x0012) la a0, msg
    .data
msg:
    .asciz "hi"
