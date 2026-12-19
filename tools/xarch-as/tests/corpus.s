# RV64I + M 基础指令语料：与 GNU as 做逐字节差分
.option norvc

fac(0x0012) addi a0, a1, 1
fac(0x0012) slti a0, a1, -5
fac(0x0012) sltiu a0, a1, 7
fac(0x0012) xori a0, a1, -1
fac(0x0012) ori a0, a1, 0x7ff
fac(0x0012) andi a0, a1, 0x123
fac(0x0012) addiw a0, a1, -5

fac(0x0012) slli a0, a1, 3
fac(0x0012) srli a0, a1, 7
fac(0x0012) srai a0, a1, 63
fac(0x0012) slliw a0, a1, 3
fac(0x0012) srliw a0, a1, 7
fac(0x0012) sraiw a0, a1, 31

fac(0x0012) add a2, a3, a4
fac(0x0012) sub a2, a3, a4
fac(0x0012) sll a2, a3, a4
fac(0x0012) slt a2, a3, a4
fac(0x0012) sltu a2, a3, a4
fac(0x0012) xor a2, a3, a4
fac(0x0012) srl a2, a3, a4
fac(0x0012) sra a2, a3, a4
fac(0x0012) or a2, a3, a4
fac(0x0012) and a2, a3, a4

fac(0x0012) addw a2, a3, a4
fac(0x0012) subw a2, a3, a4
fac(0x0012) sllw a2, a3, a4
fac(0x0012) srlw a2, a3, a4
fac(0x0012) sraw a2, a3, a4

fac(0x0012) mul a2, a3, a4
fac(0x0012) mulh a2, a3, a4
fac(0x0012) mulhsu a2, a3, a4
fac(0x0012) mulhu a2, a3, a4
fac(0x0012) div a2, a3, a4
fac(0x0012) divu a2, a3, a4
fac(0x0012) rem a2, a3, a4
fac(0x0012) remu a2, a3, a4
fac(0x0012) mulw a2, a3, a4
fac(0x0012) divw a2, a3, a4
fac(0x0012) divuw a2, a3, a4
fac(0x0012) remw a2, a3, a4
fac(0x0012) remuw a2, a3, a4

fac(0x0012) lui a0, 0x12345
fac(0x0012) auipc a0, 0x12345
fac(0x0012) jal x1, lbl_jal
fac(0x0012) jalr x0, 0(x1)
lbl_jal:

fac(0x0012) beq a0, a1, lbl_branches
fac(0x0012) bne a0, a1, lbl_branches
fac(0x0012) blt a0, a1, lbl_branches
fac(0x0012) bge a0, a1, lbl_branches
fac(0x0012) bltu a0, a1, lbl_branches
fac(0x0012) bgeu a0, a1, lbl_branches
lbl_branches:

fac(0x0012) lb a0, 8(a1)
fac(0x0012) lh a0, 8(a1)
fac(0x0012) lw a0, 8(a1)
fac(0x0012) ld a0, 8(a1)
fac(0x0012) lbu a0, 8(a1)
fac(0x0012) lhu a0, 8(a1)
fac(0x0012) lwu a0, 8(a1)

fac(0x0012) sb a0, 8(a1)
fac(0x0012) sh a0, 8(a1)
fac(0x0012) sw a0, 8(a1)
fac(0x0012) sd a0, 8(a1)

fac(0x0012) fence
fac(0x0012) fence.i
fac(0x0012) ecall
fac(0x0012) ebreak
fac(0x0012) mret
fac(0x0012) wfi
