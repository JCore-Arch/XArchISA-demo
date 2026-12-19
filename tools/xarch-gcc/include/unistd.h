/* SPDX-License-Identifier: BSD-3-Clause */
#ifndef _UNISTD_H
#define _UNISTD_H

#include <stddef.h>

extern char **environ;

int read(int fd, void *buf, size_t count);
int write(int fd, const void *buf, size_t count);
int close(int fd);
long lseek(int fd, long offset, int whence);
int openat(int dirfd, const char *path, int flags, int mode);
int unlinkat(int dirfd, const char *path, int flags);
int renameat(int olddirfd, const char *oldpath, int newdirfd,
             const char *newpath);
int access(const char *path, int mode);
int chdir(const char *path);
char *getcwd(char *buf, size_t size);
int getpid(void);
int getppid(void);

void exit(int status);
void _exit(int status);

#define R_OK 4
#define W_OK 2
#define X_OK 1
#define F_OK 0

#endif
