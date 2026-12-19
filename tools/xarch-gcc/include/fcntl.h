/* SPDX-License-Identifier: BSD-3-Clause */
#ifndef _FCNTL_H
#define _FCNTL_H

#define O_RDONLY 0
#define O_WRONLY 1
#define O_RDWR   2
#define O_CREAT  64    /* 0100 */
#define O_TRUNC  512   /* 01000 */
#define O_APPEND 1024  /* 02000 */

int openat(int dirfd, const char *path, int flags, int mode);

#endif
