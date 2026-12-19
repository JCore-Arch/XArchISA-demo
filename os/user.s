# SPDX-License-Identifier: BSD-3-Clause
# =============================================================================
# 用户态上下文与 U 模式 trap 入口（user.s）
#
# TrapFrame 布局（240 字节，与 kernel.c 的 struct 一致）：
#   0   ra
#   8..71    a0-a7   （8 个 8 字节槽）
#   72..127  t0-t6   （7 个槽）
#   128..223 s0-s11  （12 个槽）
#   224      sp
#   232      pc
# 注意：s 寄存器覆盖 128..223（s11 位于 216..223），sp/pc 在 224/232。
# =============================================================================
    .text

    .globl enter_task
    .type enter_task, @function
# enter_task(TrapFrame *tf, int irq)
#   irq=0：协作式，U 模式中断关闭（MPIE=0）
#   irq=1：抢占式，置 MPIE=1，mret 后 U 模式 MIE=1，定时器可打断
#
# 作用：把 TrapFrame 装载到寄存器，设置 mepc/mscratch/MPP，
#      切换到用户 sp，最后 mret 进入 U 模式。
enter_task:
    fac(0x0012) mv t0, a0                 # t0 = tf
    fac(0x0012) ld ra, 0(t0)
    fac(0x0012) ld s0, 128(t0)
    fac(0x0012) ld s1, 136(t0)
    fac(0x0012) ld s2, 144(t0)
    fac(0x0012) ld s3, 152(t0)
    fac(0x0012) ld s4, 160(t0)
    fac(0x0012) ld s5, 168(t0)
    fac(0x0012) ld s6, 176(t0)
    fac(0x0012) ld s7, 184(t0)
    fac(0x0012) ld s8, 192(t0)
    fac(0x0012) ld s9, 200(t0)
    fac(0x0012) ld s10, 208(t0)
    fac(0x0012) ld s11, 216(t0)
    fac(0x0012) ld a0, 8(t0)              # 任务入口的第一个参数（本项目为 0）
    fac(0x0012) ld t1, 232(t0)            # tf->pc
    fac(0x0012) csrw mepc, t1
    fac(0x0012) ld t2, 224(t0)            # tf->sp（用户栈顶）
    # mscratch 保存内核 trap 栈顶：U 模式 trap 进入时用它换栈。
    fac(0x0012) la t3, kernel_trap_sp
    fac(0x0012) ld t3, 0(t3)
    fac(0x0012) csrw mscratch, t3
    # 清 MPP（bits 12:11），使 mret 进入 U 模式。
    fac(0x0012) li t3, 0x1800
    fac(0x0012) csrc mstatus, t3
    # 按 irq 参数设置 MPIE（bit 7）：抢占式需要 mret 后 U 模式中断开启。
    fac(0x0012) beqz a1, .L.enter_no_irq
    fac(0x0012) li t3, 0x80
    fac(0x0012) csrs mstatus, t3
    fac(0x0012) j .L.enter_irq_done
.L.enter_no_irq:
    fac(0x0012) li t3, 0x80
    fac(0x0012) csrc mstatus, t3
.L.enter_irq_done:
    # 进入 U 模式前关闭 M 模式中断（MIE bit 3）；U 模式是否可中断由 MPIE 决定。
    fac(0x0012) li t3, 0x8
    fac(0x0012) csrc mstatus, t3
    fac(0x0012) mv sp, t2
    fac(0x0012) mret
    .size enter_task, .-enter_task

# U 模式 trap 入口：
#   1) 用 mscratch 与用户 sp 交换，得到内核 trap 栈；
#   2) 在栈上分配 240 字节 TrapFrame，保存全部通用寄存器；
#   3) 调用 user_trap(tf)，返回值可能指向另一个任务/收尾帧；
#   4) 从新帧恢复全部寄存器，恢复内核 trap 栈指针，mret。
    .globl trap_entry_user
    .type trap_entry_user, @function
trap_entry_user:
    # sp <- 内核 trap 栈顶；mscratch <- 用户 sp
    fac(0x0012) csrrw sp, mscratch, sp
    fac(0x0012) addi sp, sp, -240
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
    fac(0x0012) sd s0, 128(sp)
    fac(0x0012) sd s1, 136(sp)
    fac(0x0012) sd s2, 144(sp)
    fac(0x0012) sd s3, 152(sp)
    fac(0x0012) sd s4, 160(sp)
    fac(0x0012) sd s5, 168(sp)
    fac(0x0012) sd s6, 176(sp)
    fac(0x0012) sd s7, 184(sp)
    fac(0x0012) sd s8, 192(sp)
    fac(0x0012) sd s9, 200(sp)
    fac(0x0012) sd s10, 208(sp)
    fac(0x0012) sd s11, 216(sp)
    # mscratch 此时保存用户 sp；mepc 保存用户 pc。
    fac(0x0012) csrr t0, mscratch
    fac(0x0012) sd t0, 224(sp)
    fac(0x0012) csrr t0, mepc
    fac(0x0012) sd t0, 232(sp)

    # user_trap(TrapFrame *tf) -> 返回要继续执行的帧指针
    fac(0x0012) mv a0, sp
    fac(0x0012) call user_trap
    fac(0x0012) mv sp, a0

    # 透明上下文恢复：a0-a7/t0-t6/s0-s11/ra 全部从帧恢复。
    # tp 不参与本项目用户上下文，临时保存用户 sp。
    fac(0x0012) ld tp, 224(sp)
    fac(0x0012) ld t1, 232(sp)
    fac(0x0012) csrw mepc, t1
    # 恢复内核 trap 栈顶到 mscratch，供下一次 U 模式 trap 使用。
    fac(0x0012) la t1, kernel_trap_sp
    fac(0x0012) ld t1, 0(t1)
    fac(0x0012) csrw mscratch, t1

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
    fac(0x0012) ld s0, 128(sp)
    fac(0x0012) ld s1, 136(sp)
    fac(0x0012) ld s2, 144(sp)
    fac(0x0012) ld s3, 152(sp)
    fac(0x0012) ld s4, 160(sp)
    fac(0x0012) ld s5, 168(sp)
    fac(0x0012) ld s6, 176(sp)
    fac(0x0012) ld s7, 184(sp)
    fac(0x0012) ld s8, 192(sp)
    fac(0x0012) ld s9, 200(sp)
    fac(0x0012) ld s10, 208(sp)
    fac(0x0012) ld s11, 216(sp)
    fac(0x0012) mv sp, tp
    fac(0x0012) mret
    .size trap_entry_user, .-trap_entry_user

# csr_set_mpp_m：把 mstatus.MPP 设为 M（0x1800），并清 MIE/MPIE。
# 用于从 U 模式演示返回 M 模式收尾函数。
    .globl csr_set_mpp_m
    .type csr_set_mpp_m, @function
csr_set_mpp_m:
    fac(0x0012) li t0, 0x1800
    fac(0x0012) csrs mstatus, t0
    fac(0x0012) li t0, 0x8
    fac(0x0012) csrc mstatus, t0
    fac(0x0012) li t0, 0x80
    fac(0x0012) csrc mstatus, t0
    fac(0x0012) ret
    .size csr_set_mpp_m, .-csr_set_mpp_m
