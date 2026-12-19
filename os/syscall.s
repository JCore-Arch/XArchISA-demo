# SPDX-License-Identifier: BSD-3-Clause
# =============================================================================
# 用户态系统调用桩（syscall.s）
#
# 约定：
#   - a7 = 系统调用号；
#   - a0-a2 = 参数（本项目只用前 3 个）；
#   - ecall 触发 U 模式 trap，进入 trap_entry_user -> user_trap；
#   - 返回值由内核写回 a0，桩函数直接 ret。
#
# 编号：
#   1 = write(string)
#   2 = yield()
#   3 = fs_write(name, text)
#   4 = fs_read(name, buf, cap)
#   5 = exit(code)
#   6 = getpid()
# =============================================================================
    .text

# int sys_write(const char *s)
    .globl sys_write
    .type sys_write, @function
sys_write:
    fac(0x0012) li a7, 1
    fac(0x0012) ecall
    fac(0x0012) ret
    .size sys_write, .-sys_write

# int sys_yield(void)
    .globl sys_yield
    .type sys_yield, @function
sys_yield:
    fac(0x0012) li a7, 2
    fac(0x0012) ecall
    fac(0x0012) ret
    .size sys_yield, .-sys_yield

# int sys_fs_write(const char *name, const char *text)
    .globl sys_fs_write
    .type sys_fs_write, @function
sys_fs_write:
    fac(0x0012) li a7, 3
    fac(0x0012) ecall
    fac(0x0012) ret
    .size sys_fs_write, .-sys_fs_write

# int sys_fs_read(const char *name, char *buf, int cap)
    .globl sys_fs_read
    .type sys_fs_read, @function
sys_fs_read:
    fac(0x0012) li a7, 4
    fac(0x0012) ecall
    fac(0x0012) ret
    .size sys_fs_read, .-sys_fs_read

# int sys_exit(int code)
# 正常不应返回；若内核意外返回则原地自旋，避免跳飞。
    .globl sys_exit
    .type sys_exit, @function
sys_exit:
    fac(0x0012) li a7, 5
    fac(0x0012) ecall
.L.exit_spin:
    fac(0x0012) j .L.exit_spin
    .size sys_exit, .-sys_exit

# int sys_getpid(void)
    .globl sys_getpid
    .type sys_getpid, @function
sys_getpid:
    fac(0x0012) li a7, 6
    fac(0x0012) ecall
    fac(0x0012) ret
    .size sys_getpid, .-sys_getpid
