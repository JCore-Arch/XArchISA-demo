# SPDX-License-Identifier: BSD-3-Clause
# 最小运行时：Linux 风格系统调用桩（由 xarch-as 汇编）
    .text
    .globl write
    .type write, @function
write:
    fac(0x0012) li a7, 64
    fac(0x0012) ecall
    fac(0x0012) ret
    .size write, .-write

    .globl read
    .type read, @function
read:
    fac(0x0012) li a7, 63
    fac(0x0012) ecall
    fac(0x0012) ret
    .size read, .-read

    # exit() 由 libc.c 提供（负责 atexit 处理器），这里只保留 _exit 系统调用。
    .globl _exit
    .type _exit, @function
_exit:
    fac(0x0012) li a7, 93
    fac(0x0012) ecall
    fac(0x0012) ret
    .size _exit, .-_exit

    .globl close
    .type close, @function
close:
    fac(0x0012) li a7, 57
    fac(0x0012) ecall
    fac(0x0012) ret
    .size close, .-close

    .globl lseek
    .type lseek, @function
lseek:
    fac(0x0012) li a7, 62
    fac(0x0012) ecall
    fac(0x0012) ret
    .size lseek, .-lseek

    .globl openat
    .type openat, @function
openat:
    fac(0x0012) li a7, 56
    fac(0x0012) ecall
    fac(0x0012) ret
    .size openat, .-openat

    .globl unlinkat
    .type unlinkat, @function
unlinkat:
    fac(0x0012) li a7, 35
    fac(0x0012) ecall
    fac(0x0012) ret
    .size unlinkat, .-unlinkat

    .globl renameat
    .type renameat, @function
renameat:
    fac(0x0012) li a7, 38
    fac(0x0012) ecall
    fac(0x0012) ret
    .size renameat, .-renameat

    .globl access
    .type access, @function
access:
    fac(0x0012) li a7, 48
    fac(0x0012) ecall
    fac(0x0012) ret
    .size access, .-access

    .globl chdir
    .type chdir, @function
chdir:
    fac(0x0012) li a7, 49
    fac(0x0012) ecall
    fac(0x0012) ret
    .size chdir, .-chdir

    .globl __sys_getcwd
    .type __sys_getcwd, @function
__sys_getcwd:
    fac(0x0012) li a7, 17
    fac(0x0012) ecall
    fac(0x0012) ret
    .size __sys_getcwd, .-__sys_getcwd

    .globl getpid
    .type getpid, @function
getpid:
    fac(0x0012) li a7, 172
    fac(0x0012) ecall
    fac(0x0012) ret
    .size getpid, .-getpid

    .globl getppid
    .type getppid, @function
getppid:
    fac(0x0012) li a7, 173
    fac(0x0012) ecall
    fac(0x0012) ret
    .size getppid, .-getppid

    .globl dlopen
    .type dlopen, @function
dlopen:
    fac(0x0012) li a7, 1101
    fac(0x0012) ecall
    fac(0x0012) ret
    .size dlopen, .-dlopen

    .globl dlsym
    .type dlsym, @function
dlsym:
    fac(0x0012) li a7, 1102
    fac(0x0012) ecall
    fac(0x0012) ret
    .size dlsym, .-dlsym

    .globl dlclose
    .type dlclose, @function
dlclose:
    fac(0x0012) li a7, 1103
    fac(0x0012) ecall
    fac(0x0012) ret
    .size dlclose, .-dlclose

    .globl dlerror
    .type dlerror, @function
dlerror:
    fac(0x0012) li a7, 1104
    fac(0x0012) ecall
    fac(0x0012) ret
    .size dlerror, .-dlerror
