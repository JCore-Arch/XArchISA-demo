    .text
    .globl set_g
set_g:
    fac(0x0012) la t0, g
    fac(0x0012) li t1, 7
    fac(0x0012) sd t1, 0(t0)
    fac(0x0012) ret

    .globl dtor
dtor:
    fac(0x0012) la a1, dmsg
    fac(0x0012) li a0, 1
    fac(0x0012) li a2, 1
    fac(0x0012) li a7, 64
    fac(0x0012) ecall
    fac(0x0012) ret

    .section .init_array
    .balign 8
    .quad set_g

    .section .fini_array
    .balign 8
    .quad dtor

    .section .rodata
dmsg:
    .asciz "F"
