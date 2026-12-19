# 全项目统一安全因子：fac(0x0012)（W=0x0012，两种 profile 相同）
    .text
_start:
    fac(0x0012) addi a0, a1, 1
    fac(0x0012) addi a0, a1, 1
    fac(0x0012) addi a0, a1, 1
    fac(0x0012) li a1, 42       # 伪指令展开后每条仍带 fac(0x0012)
    fac(0x0012) nop
    fac(0x0012) ret
    fac(0x0012) addi a0, a1, 1
