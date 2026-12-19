# SPDX-License-Identifier: BSD-3-Clause
# =============================================================================
# xarch 启动入口（Scrt1.o）
#
# 目标：把控制权交给 glibc 风格的 __libc_start_main，由它完成：
#   1) 从 argv 推导 envp，初始化 environ 与 stdin/stdout/stderr；
#   2) 通过 __libc_csu_init -> _init 运行 .init_array 中的构造函数；
#   3) 调用 main(argc, argv, environ)；
#   4) 通过 exit(rc) 以 LIFO 顺序运行用户 atexit 处理器与 .fini_array 析构函数；
#   5) 最终执行 _exit(status) 系统调用结束进程。
#
# 入口约定（由 xarch-sim / 内核在跳转到 _start 前设置）：
#   a0 = argc
#   a1 = argv（char **，以 NULL 结尾）
#   a2 = envp（char **，以 NULL 结尾）
#   sp = 启动栈顶，16 字节对齐
#
# __libc_start_main 的原型（xarch LP64 ABI：前 8 个整型/指针参数走 a0-a7）：
#   int __libc_start_main(int (*main)(int, char **, char **),
#                         int argc, char **argv,
#                         void (*init)(void), void (*fini)(void),
#                         void (*rtld_fini)(void), void *stack_end);
#   对应寄存器：
#     a0 = main        a1 = argc      a2 = argv
#     a3 = init        a4 = fini      a5 = rtld_fini
#     a6 = stack_end
#
# 说明与约束：
#   - _start 永不返回，因此无需保存/恢复 ra、s0；
#   - t0/t1 是调用者保存寄存器，只在 call 之前使用，可安全占用；
#   - a2 入口携带 envp，但 glibc 的 __libc_start_main 不接收 envp，而是按
#     argv + argc + 1 推导；本工具链的启动栈布局保证 argv 与 envp 连续；
#   - 每条指令前的 fac(0x0012) 是 xarch 16-bit 因子前缀（默认不透明 no-op）。
# =============================================================================

    .text
    .globl _start
    .type _start, @function
_start:
    # 保存入口栈顶作为 stack_end。
    # s0 是被调用者保存寄存器；这里只在调用 __libc_start_main 之前使用，
    # 不依赖 callee 恢复，因为 _start 本身不会返回。
    fac(0x0012) mv s0, sp

    # 暂存 argc/argv。
    # 原因：a0 即将被 main 的地址覆盖；t0/t1 在 call 之前使用完毕即可。
    fac(0x0012) mv t0, a0          # t0 = argc
    fac(0x0012) mv t1, a1          # t1 = argv

    # 按 __libc_start_main 的参数顺序组装 a0-a6。
    # la 生成 PC 相对重定位（R_XARCH_PCREL_HI20 / R_XARCH_PCREL_LO12_I），
    # 由 xarch-ld 在链接期解析为 main / __libc_csu_init / __libc_csu_fini。
    fac(0x0012) la a0, main
    fac(0x0012) mv a1, t0
    fac(0x0012) mv a2, t1
    fac(0x0012) la a3, __libc_csu_init
    fac(0x0012) la a4, __libc_csu_fini
    fac(0x0012) li a5, 0           # rtld_fini：本工具链没有动态加载器回调
    fac(0x0012) mv a6, s0          # stack_end

    # 调用 glibc 风格启动函数。
    # 此处 sp 未做任何调整：入口 sp 已 16 字节对齐，call 点仍满足 ABI 要求。
    fac(0x0012) call __libc_start_main

    # __libc_start_main 的正常路径不会返回（内部调用 exit() -> _exit()）。
    # 以下代码仅作为防御性兜底：若意外返回，则执行 exit(0)。
    fac(0x0012) li a0, 0           # status = 0
    fac(0x0012) li a7, 93          # syscall 93 = exit
    fac(0x0012) ecall
    fac(0x0012) j _start           # 理论上不可达；保持入口自陷
    .size _start, .-_start
