/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * xarch_version.h — 全项目统一的版本/目标信息
 *
 * 设计目的：让驱动与各子工具的 --version / -v 输出保持一致，
 * 同时作为 gcc -v 风格配置横幅的唯一数据来源，避免各工具版本号漂移。
 */
#ifndef XARCH_VERSION_H
#define XARCH_VERSION_H

#define XARCH_VERSION        "0.7"                 /* -dumpversion */
#define XARCH_FULL_VERSION   "0.7.0"               /* -dumpfullversion / 横幅 */
#define XARCH_TARGET         "xarch-linux-gnu"
#define XARCH_CONFIGURE      "xarch-toolchain (C17, built from scratch)"
#define XARCH_THREAD_MODEL   "single"

#endif /* XARCH_VERSION_H */
