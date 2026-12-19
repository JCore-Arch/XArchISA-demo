/* SPDX-License-Identifier: BSD-3-Clause */
#ifndef _DLFCN_H
#define _DLFCN_H

/* xarch 最小动态库接口：模块由 xarch-gcc -shared 生成，
 * xarch-sim 在运行时完成符号解析与重定位。 */
#define RTLD_LAZY   1
#define RTLD_NOW    2
#define RTLD_GLOBAL 0x100

void *dlopen(const char *path, int mode);
void *dlsym(void *handle, const char *name);
int dlclose(void *handle);
char *dlerror(void);

#endif
