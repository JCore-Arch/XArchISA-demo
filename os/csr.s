# SPDX-License-Identifier: BSD-3-Clause
# =============================================================================
# 最小 M 模式 CSR 操作（csr.s）
#
# 所有指令都带 xarch 16-bit 因子前缀 fac(0x0012)。
# 这些 helper 把 C 内核需要的 CSR 访问封装成普通函数调用：
#   mtvec/mepc/mcause/mtval、mstatus.MIE、mie.MTIE、PMP entry0。
# =============================================================================
    .text

# void trap_install(void *fn)：设置 mtvec 为 trap 入口地址。
    .globl trap_install
    .type trap_install, @function
trap_install:
    fac(0x0012) csrw mtvec, a0
    fac(0x0012) ret
    .size trap_install, .-trap_install

# void irq_enable(void)：打开定时器中断。
#   mie.MTIE  = bit 7  (0x80)
#   mstatus.MIE = bit 3 (0x8)
    .globl irq_enable
    .type irq_enable, @function
irq_enable:
    fac(0x0012) li t0, 0x80
    fac(0x0012) csrs mie, t0
    fac(0x0012) li t0, 0x8
    fac(0x0012) csrs mstatus, t0
    fac(0x0012) ret
    .size irq_enable, .-irq_enable

# unsigned long csr_mcause(void)：读取 trap 原因。
    .globl csr_mcause
    .type csr_mcause, @function
csr_mcause:
    fac(0x0012) csrr a0, mcause
    fac(0x0012) ret
    .size csr_mcause, .-csr_mcause

# void csr_set_mepc(unsigned long pc)：设置 trap 返回地址。
    .globl csr_set_mepc
    .type csr_set_mepc, @function
csr_set_mepc:
    fac(0x0012) csrw mepc, a0
    fac(0x0012) ret
    .size csr_set_mepc, .-csr_set_mepc

# void cpu_wfi(void)：等待中断（模拟器会推进 mtime 后返回）。
    .globl cpu_wfi
    .type cpu_wfi, @function
cpu_wfi:
    fac(0x0012) wfi
    fac(0x0012) ret
    .size cpu_wfi, .-cpu_wfi

# unsigned long irq_save(void)：
#   返回 mstatus.MIE 的旧值（0 或 0x8），并关闭 MIE。
#   用于保护内核临界区/日志输出。
    .globl irq_save
    .type irq_save, @function
irq_save:
    fac(0x0012) csrr a0, mstatus
    fac(0x0012) andi a0, a0, 8
    fac(0x0012) li t0, 8
    fac(0x0012) csrc mstatus, t0
    fac(0x0012) ret
    .size irq_save, .-irq_save

# void irq_restore(unsigned long flags)：仅当旧值含 MIE 时重新打开。
    .globl irq_restore
    .type irq_restore, @function
irq_restore:
    fac(0x0012) andi a0, a0, 8
    fac(0x0012) beqz a0, .L.irq_restore_done
    fac(0x0012) li t0, 8
    fac(0x0012) csrs mstatus, t0
.L.irq_restore_done:
    fac(0x0012) ret
    .size irq_restore, .-irq_restore

# unsigned long csr_mtval(void)：读取 trap 附加信息（如 fault 地址）。
    .globl csr_mtval
    .type csr_mtval, @function
csr_mtval:
    fac(0x0012) csrr a0, mtval
    fac(0x0012) ret
    .size csr_mtval, .-csr_mtval

# 极简 PMP：U 模式仅允许访问 0..64MiB RAM（R/W/X），禁止 MMIO。
# pmpaddr0=0x007FFFFF -> NAPOT 64MiB；pmpcfg0=0x1F -> R/W/X + NAPOT。
# 只配置 entry0，不做 per-task 隔离。
    .globl pmp_init
    .type pmp_init, @function
pmp_init:
    fac(0x0012) li t0, 0x007FFFFF
    fac(0x0012) csrw pmpaddr0, t0
    fac(0x0012) li t0, 0x1F
    fac(0x0012) csrw pmpcfg0, t0
    fac(0x0012) ret
    .size pmp_init, .-pmp_init
