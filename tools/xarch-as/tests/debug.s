    .text
    .globl f
f:
    fac(0x0012) ret

    .section .debug_info
    .long 1
    .quad f

    .section .debug_abbrev
    .uleb128 624485
    .sleb128 -123456

    .section .debug_str
.L.ds:
    .asciz "dw"

    .section .debug_line
    .long .L.ds
