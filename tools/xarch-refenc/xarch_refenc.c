/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * xarch_refenc.c — xarch 参考编码器（C17）
 *
 * 功能：把 (profile, factor, RISC-V 指令字) 编码成 xarch 线缆字节。
 * 不做汇编解析；用于验证 ISA 规范 §6 的编码示例，并作为 as 的最小种子。
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../common/xarch_log.h"
#include "../common/xarch_version.h"

typedef enum {
    PROF_NOP = 0,   /* 前缀存在，无因子 = 0x0001（c.nop） */
    PROF_ZERO = 1,  /* 前缀存在，无因子 = 0x0000 */
    PROF_NONE = 2   /* 不写前缀（P1-RV） */
} profile_t;

#define XF_KIND(f)    (((uint16_t)(f) >> 13) & 0x7u)
#define XF_ID(f)      (((uint16_t)(f) >>  8) & 0x1Fu)
#define XF_PAYLOAD(f) ( (uint16_t)(f)        & 0xFFu)

static int xarch_factor_valid(uint16_t f)
{
    return f != 0x0001u;                 /* 除保留值外均为合法因子 */
}

static const char *profile_name(profile_t p)
{
    switch (p) {
    case PROF_NOP: return "nop";
    case PROF_ZERO: return "zero";
    case PROF_NONE: return "none";
    default: return "?";
    }
}

static int parse_profile(const char *s, profile_t *out)
{
    if (strcmp(s, "nop") == 0)  { *out = PROF_NOP;  return 0; }
    if (strcmp(s, "zero") == 0) { *out = PROF_ZERO; return 0; }
    if (strcmp(s, "none") == 0) { *out = PROF_NONE; return 0; }
    return -1;
}

static int parse_u32(const char *s, uint32_t *out)
{
    char *end = NULL;
    unsigned long v;

    if (s == NULL || *s == '\0')
        return -1;
    v = strtoul(s, &end, 0);
    if (end == s || *end != '\0' || v > 0xFFFFFFFFul)
        return -1;
    *out = (uint32_t)v;
    return 0;
}

/*
 * xarch_encode - 生成线缆字节
 * @factor: 逻辑因子（0 = 无因子）
 * @insn:   RISC-V 指令字（低 2 位为 11 表示 32 位，否则 16 位）
 * @prof:   profile
 * @out:    至少 6 字节
 * 返回字节数；*err 置 1 表示因子非法。
 */
static size_t xarch_encode(uint16_t factor, uint32_t insn, profile_t prof,
                           uint8_t out[6], int *err)
{
    int insn32;
    size_t ilen, i;

    *err = 0;
    if (!xarch_factor_valid(factor)) {
        *err = 1;
        return 0;
    }

    /* RISC-V: bits[1:0] == 11 表示 32 位指令，否则为 16 位 RVC */
    insn32 = ((insn & 0x3u) == 0x3u);
    ilen = insn32 ? 4u : 2u;

    if (prof == PROF_NONE) {
        for (i = 0; i < ilen; i++)
            out[i] = (uint8_t)(insn >> (8u * i));
        return ilen;
    }

    {
        uint16_t wire = (factor == 0x0000u)
            ? (prof == PROF_NOP ? 0x0001u : 0x0000u)
            : factor;
        out[0] = (uint8_t)(wire & 0xFFu);
        out[1] = (uint8_t)(wire >> 8);
    }
    for (i = 0; i < ilen; i++)
        out[2u + i] = (uint8_t)(insn >> (8u * i));
    return 2u + ilen;
}

static void to_hex(const uint8_t *b, size_t n, char *out, size_t cap)
{
    static const char digits[] = "0123456789abcdef";
    size_t i, p = 0;

    for (i = 0; i < n && p + 3u < cap; i++) {
        if (i != 0)
            out[p++] = ' ';
        out[p++] = digits[(b[i] >> 4) & 0xFu];
        out[p++] = digits[b[i] & 0xFu];
    }
    out[p] = '\0';
}

static void usage(const char *prog)
{
    printf("usage: %s --profile nop|zero|none --factor 0xNNNN|none "
           "--insn 0xNNNNNNNN [--log FILE]\n", prog);
    printf("       %s --selftest [--log FILE]\n", prog);
    printf("       %s --version\n", prog);
}

struct test_case {
    profile_t prof;
    uint16_t factor;
    uint32_t insn;
    const char *expect; /* 期望的十六进制字节串；NULL 表示应报错 */
};

static int run_selftest(void)
{
    static const struct test_case cases[] = {
        /* ISA 规范 §6 示例 */
        { PROF_NOP,  0x0012u, 0x00158513u, "12 00 13 85 15 00" },
        { PROF_NOP,  0x0000u, 0x00158513u, "01 00 13 85 15 00" },
        { PROF_ZERO, 0x0000u, 0x00158513u, "00 00 13 85 15 00" },
        { PROF_NOP,  0x2008u, 0x00000505u, "08 20 05 05" },
        { PROF_NOP,  0x2008u, 0x00158513u, "08 20 13 85 15 00" },
        { PROF_NOP,  0x0000u, 0x00008082u, "01 00 82 80" },
        { PROF_NONE, 0x0000u, 0x00158513u, "13 85 15 00" },
        /* 32 位 ret（.option norvc） */
        { PROF_NOP,  0x0000u, 0x00008067u, "01 00 67 80 00 00" },
        /* 非法因子（0x0001 保留；0x0002 是合法的不透明因子） */
        { PROF_NOP,  0x0001u, 0x00158513u, NULL },
        { PROF_NOP,  0x0002u, 0x00158513u, "02 00 13 85 15 00" },
        { PROF_ZERO, 0x0001u, 0x00158513u, NULL },
    };
    size_t i;
    int failed = 0;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        uint8_t out[6];
        int err = 0;
        size_t n = xarch_encode(cases[i].factor, cases[i].insn,
                                cases[i].prof, out, &err);
        char got[32];

        if (cases[i].expect == NULL) {
            if (!err) {
                to_hex(out, n, got, sizeof(got));
                printf("FAIL case %zu: expected error, got [%s]\n", i, got);
                failed++;
            }
            continue;
        }
        if (err) {
            printf("FAIL case %zu: unexpected error\n", i);
            failed++;
            continue;
        }
        to_hex(out, n, got, sizeof(got));
        if (strcmp(got, cases[i].expect) != 0) {
            printf("FAIL case %zu: got [%s], want [%s]\n", i, got, cases[i].expect);
            failed++;
        }
    }

    if (failed == 0)
        printf("selftest: %zu cases passed\n", sizeof(cases) / sizeof(cases[0]));
    else
        printf("selftest: %d failed\n", failed);
    XLOG("refenc: selftest cases=%zu failed=%d",
         sizeof(cases) / sizeof(cases[0]), failed);
    return failed ? 1 : 0;
}

int main(int argc, char **argv)
{
    profile_t prof = PROF_NOP;
    uint16_t factor = 0;
    uint32_t insn = 0;
    int have_insn = 0;
    const char *logpath = NULL;
    int i;

    xlog_open(logpath);
    atexit(xlog_close);

    if (argc == 2 && strcmp(argv[1], "--selftest") == 0)
        return run_selftest();
    if (argc == 2 && (strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0)) {
        usage(argv[0]);
        return 0;
    }
    if (argc == 2 && (strcmp(argv[1], "--version") == 0 || strcmp(argv[1], "-v") == 0)) {
        printf("xarch-refenc (xarch-toolchain) %s\n", XARCH_FULL_VERSION);
        return 0;
    }

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--profile") == 0 && i + 1 < argc) {
            if (parse_profile(argv[++i], &prof) != 0) {
                fprintf(stderr, "bad profile: %s\n", argv[i]);
                return 1;
            }
        } else if (strcmp(argv[i], "--log") == 0 && i + 1 < argc) {
            logpath = argv[++i];
            xlog_close();
            xlog_open(logpath);
        } else if (strcmp(argv[i], "--factor") == 0 && i + 1 < argc) {
            const char *fv = argv[++i];
            if (strcmp(fv, "none") == 0) {
                factor = 0;
            } else {
                uint32_t v;
                if (parse_u32(fv, &v) != 0 || v > 0xFFFFu) {
                    fprintf(stderr, "bad factor: %s\n", fv);
                    return 1;
                }
                factor = (uint16_t)v;
            }
        } else if (strcmp(argv[i], "--insn") == 0 && i + 1 < argc) {
            if (parse_u32(argv[++i], &insn) != 0) {
                fprintf(stderr, "bad insn: %s\n", argv[i]);
                return 1;
            }
            have_insn = 1;
        } else {
            fprintf(stderr, "unknown argument: %s\n", argv[i]);
            usage(argv[0]);
            return 1;
        }
    }

    if (!have_insn) {
        fprintf(stderr, "missing --insn\n");
        usage(argv[0]);
        return 1;
    }

    {
        uint8_t out[6];
        int err = 0;
        size_t n = xarch_encode(factor, insn, prof, out, &err);
        XLOG("refenc: profile=%s factor=0x%04x insn=0x%08x err=%d bytes=%zu",
             profile_name(prof), factor, insn, err, n);
        if (err) {
            fprintf(stderr, "invalid factor 0x%04x\n", factor);
            return 1;
        }
        {
            char buf[32];
            to_hex(out, n, buf, sizeof(buf));
            printf("%s\n", buf);
        }
    }
    return 0;
}
