    .text
    .globl _start
_start:
    fac(0x0012) addi sp, sp, -16
    fac(0x0012) li t0, 42
    fac(0x0012) sd t0, 0(sp)
    fac(0x0012) ld t1, 0(sp)
    fac(0x0012) addi t1, t1, 1
    fac(0x0012) li a7, 93
    fac(0x0012) mv a0, t1
    fac(0x0012) ecall
