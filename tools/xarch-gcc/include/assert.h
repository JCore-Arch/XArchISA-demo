/* SPDX-License-Identifier: BSD-3-Clause */
#ifndef _ASSERT_H
#define _ASSERT_H

void __assert_fail(const char *msg);

#ifdef NDEBUG
#define assert(expr) ((void)0)
#else
#define assert(expr) ((expr) ? (void)0 : __assert_fail("assertion failed"))
#endif

#define static_assert(expr, msg) ((void)0)

#endif
