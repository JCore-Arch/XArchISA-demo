/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * xarch_strmap.h — 工具链共享的“字符串 -> 下标”哈希表
 *
 * 设计目的：
 *   - 汇编器与链接器都需要按名字频繁查找符号。原实现用数组线性扫描，
 *     复杂度 O(n^2)，大型输入（如 myrelf.x.16）会明显放大耗时；
 *   - 抽出公共实现，避免两个工具各写一份，行为保持一致；
 *   - 只保存“名字指针 + 下标”，不复制字符串、不改变调用方数组顺序，
 *     因此符号表输出顺序仍与插入顺序一致（确定性产物）。
 *
 * 使用约束：key 的生命周期必须由调用方保证（通常指向符号表里的 name）。
 */
#ifndef XARCH_STRMAP_H
#define XARCH_STRMAP_H

#include <stddef.h>

typedef struct {
    const char **keys;   /* 桶内键；NULL 表示空桶 */
    size_t *vals;        /* 对应的值（调用方语义自定，通常是符号下标） */
    size_t cap;          /* 桶数量，始终为 2 的幂 */
    size_t n;            /* 已插入元素个数 */
} StrMap;

void strmap_init(StrMap *m);
void strmap_free(StrMap *m);

/* 命中返回 1 并写出 *val；未命中返回 0。 */
int strmap_get(const StrMap *m, const char *key, size_t *val);

/* 插入或覆盖；内部按需扩容并重建哈希。 */
void strmap_put(StrMap *m, const char *key, size_t val);

#endif /* XARCH_STRMAP_H */
