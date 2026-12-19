# SPDX-License-Identifier: BSD-3-Clause
# =============================================================================
# M 模式 trap 入口（trap.s）
#
# 进入时 CPU 已切到 M 模式，mepc/mcause/mtval 由硬件保存。
# 这里只保存“调用者保存寄存器 + ra”：
#   ra, a0-a7, t0-t6 = 16 个 8 字节槽 = 128 字节。
# s0-s11 是 C ABI 的被调用者保存寄存器，trap_handler 会自行遵守，
# 因此无需在这里保存/恢复。
#
# 调用 trap_handler(mcause, mepc)；处理器可修改 mepc（例如跳过 ecall），
# 返回后恢复现场并 mret。
#
# 注意：本入口不切换栈；M 模式中断使用当前内核栈。
# =============================================================================
    .text
    .balign 4
    .globl trap_entry
    .type trap_entry, @function
trap_entry:
    # 分配 128 字节 trap 帧（16 字节对齐保持）
    fac(0x0012) addi sp, sp, -128
    fac(0x0012) sd ra, 0(sp)
    fac(0x0012) sd a0, 8(sp)
    fac(0x0012) sd a1, 16(sp)
    fac(0x0012) sd a2, 24(sp)
    fac(0x0012) sd a3, 32(sp)
    fac(0x0012) sd a4, 40(sp)
    fac(0x0012) sd a5, 48(sp)
    fac(0x0012) sd a6, 56(sp)
    fac(0x0012) sd a7, 64(sp)
    fac(0x0012) sd t0, 72(sp)
    fac(0x0012) sd t1, 80(sp)
    fac(0x0012) sd t2, 88(sp)
    fac(0x0012) sd t3, 96(sp)
    fac(0x0012) sd t4, 104(sp)
    fac(0x0012) sd t5, 112(sp)
    fac(0x0012) sd t6, 120(sp)

    # trap_handler(cause, epc)
    fac(0x0012) csrr a0, mcause
    fac(0x0012) csrr a1, mepc
    fac(0x0012) call trap_handler

    # 恢复现场
    fac(0x0012) ld ra, 0(sp)
    fac(0x0012) ld a0, 8(sp)
    fac(0x0012) ld a1, 16(sp)
    fac(0x0012) ld a2, 24(sp)
    fac(0x0012) ld a3, 32(sp)
    fac(0x0012) ld a4, 40(sp)
    fac(0x0012) ld a5, 48(sp)
    fac(0x0012) ld a6, 56(sp)
    fac(0x0012) ld a7, 64(sp)
    fac(0x0012) ld t0, 72(sp)
    fac(0x0012) ld t1, 80(sp)
    fac(0x0012) ld t2, 88(sp)
    fac(0x0012) ld t3, 96(sp)
    fac(0x0012) ld t4, 104(sp)
    fac(0x0012) ld t5, 112(sp)
    fac(0x0012) ld t6, 120(sp)
    fac(0x0012) addi sp, sp, 128
    fac(0x0012) mret
    .size trap_entry, .-trap_entry
