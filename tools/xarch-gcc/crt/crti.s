# SPDX-License-Identifier: BSD-3-Clause
# =============================================================================
# crti.s — .init / .fini 的“序言”与 glibc 兼容的 csu 入口
#
# 链接顺序（由 xarch-gcc 驱动保证）：
#   Scrt1.o  crti.o  crtbeginS.o  <用户目标文件>  crtendS.o  crtn.o
#
# .init / .fini 采用“三段拼接”模型：
#   crti.o      提供函数序言（本文件：保存 ra/s0、建立帧指针）
#   crtbeginS.o 提供构造/析构数组遍历循环
#   crtn.o      提供函数尾声（恢复 ra/s0、ret）
# 链接器把同名的 .init 段按输入顺序拼接，因此 _init 的最终代码是：
#   crti 序言 -> crtbeginS 的 .init_array 循环 -> crtn 尾声
# _fini 同理（.fini_array）。
#
# 调用关系：
#   __libc_start_main
#     -> __libc_csu_init -> _init  -> 构造函数
#     -> main
#     -> exit -> __libc_csu_fini -> _fini -> 析构函数
# =============================================================================

# -----------------------------------------------------------------------------
# _init 序言
# 分配 16 字节栈帧（保持 16 字节对齐：入口 sp 对齐，-16 后仍对齐）；
# ra 存 8(sp)，s0 存 0(sp)，并把 s0 设为当前帧指针，供 crtn.s 的尾声恢复。
# -----------------------------------------------------------------------------
    .section .init
    .globl _init
    .type _init, @function
_init:
    fac(0x0012) addi sp, sp, -16
    fac(0x0012) sd ra, 8(sp)
    fac(0x0012) sd s0, 0(sp)
    fac(0x0012) mv s0, sp

# -----------------------------------------------------------------------------
# _fini 序言
# 与 _init 相同；.fini 段后续由 crtbeginS.o 的析构循环和 crtn.o 的尾声补齐。
# -----------------------------------------------------------------------------
    .section .fini
    .globl _fini
    .type _fini, @function
_fini:
    fac(0x0012) addi sp, sp, -16
    fac(0x0012) sd ra, 8(sp)
    fac(0x0012) sd s0, 0(sp)
    fac(0x0012) mv s0, sp

# -----------------------------------------------------------------------------
# glibc 兼容的 csu 入口
#
# __libc_start_main 的 init/fini 参数是函数指针；这里提供与 glibc 同名的
# __libc_csu_init / __libc_csu_fini，内部只调用 _init / _fini。
# 这样第三方 crt1.o 或按 glibc 习惯生成的启动代码可以直接复用。
#
# 两个 wrapper 都保存/恢复 ra：_init/_fini 内部虽然也会保存 ra，但 wrapper
# 不能假设 callee 一定遵守；显式保存可保证返回地址在任意实现下都正确。
# 注意：这里不保存 s0，因为 _init/_fini 的序言/尾声会自行保存与恢复 s0。
# -----------------------------------------------------------------------------
    .text
    .globl __libc_csu_init
    .type __libc_csu_init, @function
__libc_csu_init:
    fac(0x0012) addi sp, sp, -16
    fac(0x0012) sd ra, 8(sp)
    fac(0x0012) call _init
    fac(0x0012) ld ra, 8(sp)
    fac(0x0012) addi sp, sp, 16
    fac(0x0012) ret
    .size __libc_csu_init, .-__libc_csu_init

    .globl __libc_csu_fini
    .type __libc_csu_fini, @function
__libc_csu_fini:
    fac(0x0012) addi sp, sp, -16
    fac(0x0012) sd ra, 8(sp)
    fac(0x0012) call _fini
    fac(0x0012) ld ra, 8(sp)
    fac(0x0012) addi sp, sp, 16
    fac(0x0012) ret
    .size __libc_csu_fini, .-__libc_csu_fini
