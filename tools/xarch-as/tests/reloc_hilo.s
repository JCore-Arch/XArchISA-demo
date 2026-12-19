    .text
    fac(0x0012) lui a0, %hi(msg)
    fac(0x0012) addi a0, a0, %lo(msg)
    .data
msg:
    .word 1
