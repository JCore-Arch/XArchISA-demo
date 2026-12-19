/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * xarch_strmap.c — 开放寻址字符串哈希表（FNV-1a + 线性探测）
 *
 * 采用 2 的幂桶数量与 70% 装载因子，查找/插入平均 O(1)。
 * 只存键指针和值，不拥有字符串，避免额外拷贝与释放责任不清。
 */
#include "xarch_strmap.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void strmap_oom(void)
{
    fprintf(stderr, "xarch: out of memory in strmap\n");
    exit(1);
}

static uint64_t str_hash(const char *s)
{
    uint64_t h = 1469598103934665603ULL;   /* FNV-1a 64-bit offset basis */
    while (*s != '\0') {
        h ^= (unsigned char)*s++;
        h *= 1099511628211ULL;             /* FNV prime */
    }
    return h;
}

void strmap_init(StrMap *m)
{
    m->keys = NULL;
    m->vals = NULL;
    m->cap = 0;
    m->n = 0;
}

void strmap_free(StrMap *m)
{
    free(m->keys);
    free(m->vals);
    strmap_init(m);
}

/* 在给定桶数组中探测；找到则返回桶下标，否则返回可插入的空桶下标。 */
static size_t strmap_probe(const char **keys, size_t cap, const char *key)
{
    size_t i = (size_t)str_hash(key) & (cap - 1u);
    while (keys[i] != NULL && strcmp(keys[i], key) != 0)
        i = (i + 1u) & (cap - 1u);
    return i;
}

int strmap_get(const StrMap *m, const char *key, size_t *val)
{
    size_t i;
    if (m->cap == 0)
        return 0;
    i = strmap_probe(m->keys, m->cap, key);
    if (m->keys[i] == NULL)
        return 0;
    if (val != NULL)
        *val = m->vals[i];
    return 1;
}

/* 扩容并重建哈希；只在插入时调用。 */
static void strmap_grow(StrMap *m)
{
    size_t newcap = m->cap ? m->cap * 2u : 64u;
    const char **nkeys = calloc(newcap, sizeof(*nkeys));
    size_t *nvals = malloc(newcap * sizeof(*nvals));
    size_t i;

    if (nkeys == NULL || nvals == NULL)
        strmap_oom();
    for (i = 0; i < m->cap; i++) {
        if (m->keys[i] != NULL) {
            size_t j = strmap_probe(nkeys, newcap, m->keys[i]);
            nkeys[j] = m->keys[i];
            nvals[j] = m->vals[i];
        }
    }
    free(m->keys);
    free(m->vals);
    m->keys = nkeys;
    m->vals = nvals;
    m->cap = newcap;
}

void strmap_put(StrMap *m, const char *key, size_t val)
{
    size_t i;
    if (m->cap == 0 || (m->n + 1u) * 10u >= m->cap * 7u)
        strmap_grow(m);
    i = strmap_probe(m->keys, m->cap, key);
    if (m->keys[i] == NULL) {
        m->keys[i] = key;
        m->n++;
    }
    m->vals[i] = val;
}
