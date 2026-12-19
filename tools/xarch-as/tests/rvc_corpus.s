# xarch-as 整数 RVC 语料：与 GNU as (rv64imc) 逐字节对比
    .text
_start:
    c.nop
    c.ebreak
    c.addi a0, 15
    c.addiw a0, -16
    c.li a0, -32
    c.lui a0, 1
    c.addi16sp sp, -64
    c.addi16sp sp, 64
    c.addi4spn s0, sp, 16
    c.addi4spn a0, sp, 1020
    c.slli a0, 5
    c.srli s0, 31
    c.srai s1, 63
    c.andi a0, -1
    c.sub a0, a1
    c.xor a0, a1
    c.or a0, a1
    c.and a0, a1
    c.subw a0, a1
    c.addw a0, a1
    c.mv a0, a1
    c.add a0, a1
    c.jr a0
    c.jalr a1
    c.j .Ldone
    c.beqz a0, .Ldone
    c.bnez a1, .Ldone
    c.lw a0, 4(a1)
    c.sw a0, 4(a1)
    c.ld a0, 8(a1)
    c.sd a0, 8(a1)
    c.lwsp a0, 4(sp)
    c.swsp a0, 4(sp)
    c.ldsp a0, 8(sp)
    c.sdsp a0, 8(sp)
.Ldone:
    c.nop
