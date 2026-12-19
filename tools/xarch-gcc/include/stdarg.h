/* SPDX-License-Identifier: BSD-3-Clause */
#ifndef _STDARG_H
#define _STDARG_H

/*
 * xarch 简化变长参数 ABI：
 *   - va_list 就是 char *，指向当前 8 字节参数槽；
 *   - 变长函数入口把 a0-a7 溢出到 64 字节保存区；
 *   - va_arg 按 type 读取后前进 8 字节。
 */
typedef char *va_list;

#define va_start(ap, last) __builtin_va_start(ap, last)
#define va_end(ap)         ((void)0)
#define va_arg(ap, type)   __builtin_va_arg(ap, type)
#define va_copy(d, s)      ((d) = (s))

#endif
