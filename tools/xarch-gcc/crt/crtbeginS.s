# SPDX-License-Identifier: BSD-3-Clause
# =============================================================================
# crtbeginS.s — 构造/析构数组遍历 + GCC/glibc 兼容符号
#
# 本文件不定义独立函数，而是把代码插入到 _init / _fini 的中间：
#   crti.o 序言 -> 本文件的 .init/.fini 代码 -> crtn.o 尾声
# 因此这里的 .init 代码在 _init 被调用时执行，.fini 代码在 _fini 被调用时执行。
#
# 数组边界符号 __init_array_start/__init_array_end 与
# __fini_array_start/__fini_array_end 由 xarch-ld 在链接期根据
# .init_array / .fini_array 段自动生成；每个元素是一个 8 字节函数指针。
# =============================================================================

# -----------------------------------------------------------------------------
# .init：遍历 .init_array，调用所有构造函数
#
# 寄存器分配：
#   s1 = 当前元素地址（cursor）
#   s2 = 结束地址（end）
#   s3 = 当前函数指针
#
# 为什么用 s1/s2/s3 而不是 t0-t6：
#   构造函数是普通 C 函数，按 ABI 可以破坏所有调用者保存寄存器（t0-t6/a0-a7）；
#   循环状态必须放在被调用者保存寄存器中，才能跨构造函数调用保持有效。
#
# 栈帧：分配 32 字节（4 个 8 字节槽），入口 sp 16 字节对齐，-32 后仍对齐。
# 保存 ra/s1/s2/s3，循环结束后按相反顺序恢复。
# -----------------------------------------------------------------------------
    .section .init
    fac(0x0012) addi sp, sp, -32
    fac(0x0012) sd ra, 24(sp)
    fac(0x0012) sd s1, 16(sp)
    fac(0x0012) sd s2, 8(sp)
    fac(0x0012) sd s3, 0(sp)

    # s1 = &__init_array_start, s2 = &__init_array_end
    fac(0x0012) la s1, __init_array_start
    fac(0x0012) la s2, __init_array_end

.L.crtb_ia_loop:
    # 无符号比较：地址空间内 cursor >= end 时结束。
    fac(0x0012) bgeu s1, s2, .L.crtb_ia_done
    # 取出当前构造函数指针并调用。
    # jalr 会把返回地址写入 ra；原始 ra 已保存在 24(sp)，循环结束后恢复。
    fac(0x0012) ld s3, 0(s1)
    fac(0x0012) jalr ra, 0(s3)
    # 前进到下一个 8 字节函数指针。
    fac(0x0012) addi s1, s1, 8
    fac(0x0012) j .L.crtb_ia_loop

.L.crtb_ia_done:
    # 恢复被调用者保存寄存器与 ra，释放 32 字节栈帧。
    fac(0x0012) ld s3, 0(sp)
    fac(0x0012) ld s2, 8(sp)
    fac(0x0012) ld s1, 16(sp)
    fac(0x0012) ld ra, 24(sp)
    fac(0x0012) addi sp, sp, 32

# -----------------------------------------------------------------------------
# .fini：遍历 .fini_array，调用所有析构函数
# 结构与 .init 完全对称；注意析构函数的执行顺序由 .fini_array 的布局决定，
# atexit 处理器则由 libc 的 exit() 以 LIFO 顺序执行。
# -----------------------------------------------------------------------------
    .section .fini
    fac(0x0012) addi sp, sp, -32
    fac(0x0012) sd ra, 24(sp)
    fac(0x0012) sd s1, 16(sp)
    fac(0x0012) sd s2, 8(sp)
    fac(0x0012) sd s3, 0(sp)
    fac(0x0012) la s1, __fini_array_start
    fac(0x0012) la s2, __fini_array_end
.L.crtb_fa_loop:
    fac(0x0012) bgeu s1, s2, .L.crtb_fa_done
    fac(0x0012) ld s3, 0(s1)
    fac(0x0012) jalr ra, 0(s3)
    fac(0x0012) addi s1, s1, 8
    fac(0x0012) j .L.crtb_fa_loop
.L.crtb_fa_done:
    fac(0x0012) ld s3, 0(sp)
    fac(0x0012) ld s2, 8(sp)
    fac(0x0012) ld s1, 16(sp)
    fac(0x0012) ld ra, 24(sp)
    fac(0x0012) addi sp, sp, 32

# -----------------------------------------------------------------------------
# 数组项：与 GCC 的 crtbegin 保持同名/同布局，便于第三方目标文件混链。
#   frame_dummy        传统上用于注册 EH frame；本运行时为空实现。
#   __do_global_dtors_aux 传统上用于 DSO 析构；本运行时为空实现。
# 用户构造函数/析构函数由编译器写入 .init_array/.fini_array，
# 会被上面的循环统一调用。
# -----------------------------------------------------------------------------
    .section .init_array
    .balign 8
    .quad frame_dummy

    .section .fini_array
    .balign 8
    .quad __do_global_dtors_aux

# -----------------------------------------------------------------------------
# 空实现：保留符号以兼容 GCC 生成的启动/结束序列。
# -----------------------------------------------------------------------------
    .text
    .type frame_dummy, @function
frame_dummy:
    fac(0x0012) ret
    .size frame_dummy, .-frame_dummy

    .type __do_global_dtors_aux, @function
__do_global_dtors_aux:
    fac(0x0012) ret
    .size __do_global_dtors_aux, .-__do_global_dtors_aux

# -----------------------------------------------------------------------------
# __dso_handle：glibc/C++ ABI 中用于 __cxa_atexit 的 DSO 标识。
# 本工具链是单镜像、无 C++ 异常/DSO 析构的运行时，因此置 0；
# 保留 hidden 全局符号是为了让按 glibc 习惯生成的目标文件仍可链接。
# .hidden 表示不导出到动态符号表；.balign 8 保证指针宽度对齐。
# -----------------------------------------------------------------------------
    .data
    .globl __dso_handle
    .hidden __dso_handle
    .type __dso_handle, @object
    .balign 8
__dso_handle:
    .quad 0
    .size __dso_handle, 8
