    .text
    .globl _start
_start:
    fac(0x0012) lui a0, %hi(msg)
    fac(0x0012) addi a0, a0, %lo(msg)
    fac(0x0012) j _start
    .data
    .globl msg
msg:
    .word 0x1234
