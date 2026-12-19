# SPDX-License-Identifier: BSD-3-Clause
# =============================================================================
# xarch-os 启动入口（boot.s）
#
# xarch-fsim 加载 kernel.elf 后跳到 _start。这里只做两件事：
#   1) 把 sp 指向 16 KiB 内核栈顶（stack_top，16 字节对齐）；
#   2) 调用 C 入口 kmain。
# kmain 正常不会返回；若返回则原地自陷，便于调试。
#
# 注意：入口尚未设置 gp/tp；本内核不使用它们，因此无需初始化。
# =============================================================================
    .text
    .globl _start
    .type _start, @function
_start:
    fac(0x0012) la sp, stack_top
    fac(0x0012) call kmain
.L.hang:
    fac(0x0012) j .L.hang
    .size _start, .-_start

# 16 KiB 内核栈；stack_top 指向高地址端（栈向下增长）。
# .balign 16 保证 ABI 要求的 16 字节栈对齐。
    .bss
    .balign 16
    .globl stack_bottom
stack_bottom:
    .zero 16384
    .globl stack_top
stack_top:
