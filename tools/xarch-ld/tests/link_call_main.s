    .text
    .globl _start
_start:
    fac(0x0012) call func
    fac(0x0012) j _start
