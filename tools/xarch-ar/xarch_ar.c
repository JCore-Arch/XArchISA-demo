/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * xarch_ar.c — xarch 静态库归档工具（C17）
 *
 * 支持：
 *   xarch-ar rcs lib.a a.o b.o   创建/替换/追加成员
 *   xarch-ar t lib.a             列出成员
 *   xarch-ar x lib.a [name...]   解包成员
 *
 * 归档格式（Unix ar(5)）：
 *   "!<arch>\n" 魔数 + 若干成员；每个成员 = 60 字节头 + 数据 + 可选 1 字节填充。
 *   头字段：name[16] mtime[12] uid[6] gid[6] mode[8] size[10] "`\n"。
 *   成员数据按 2 字节对齐（奇数大小补 1 字节）。
 *
 * 长名：
 *   - GNU 格式：先写 "//" 长名表成员，成员头用 "/<offset>" 引用；
 *   - 兼容读取 BSD "#1/<len>"（名字嵌在成员数据开头）。
 *
 * 不写 "/" 符号索引：本项目 xarch-ld 会按需扫描每个成员的 ELF 符号表，
 * 因此归档可以被链接器直接消费，无需 ranlib。
 *
 * 写入采用 "目标.tmp + rename" 的原子替换，避免写一半损坏原归档。
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <ctype.h>
#include <sys/stat.h>
#include <unistd.h>

/* 统一错误出口：打印 "xarch-ar: ..." 后 exit(1)。 */
static _Noreturn void die(const char *msg)
{
    fprintf(stderr, "xarch-ar: %s\n", msg);
    exit(1);
}

static void *xmalloc(size_t n)
{
    void *p = malloc(n ? n : 1);
    if (p == NULL)
        die("out of memory");
    return p;
}

static void *xrealloc(void *p, size_t n)
{
    void *q = realloc(p, n ? n : 1);
    if (q == NULL)
        die("out of memory");
    return q;
}

static char *xstrdup(const char *s)
{
    size_t n = strlen(s) + 1;
    char *p = xmalloc(n);
    memcpy(p, s, n);
    return p;
}

/* 读入整个文件；失败直接退出。缓冲区由 malloc 分配。 */
static uint8_t *read_file(const char *path, size_t *out)
{
    FILE *f = fopen(path, "rb");
    long sz;
    uint8_t *p;
    if (f == NULL)
        die(path);
    if (fseek(f, 0, SEEK_END) != 0)
        die("seek failed");
    sz = ftell(f);
    if (sz < 0)
        die("ftell failed");
    rewind(f);
    p = xmalloc((size_t)sz);
    if (sz > 0 && fread(p, 1, (size_t)sz, f) != (size_t)sz)
        die("read failed");
    fclose(f);
    *out = (size_t)sz;
    return p;
}

/* Member：一个归档成员的内存副本。data 指向独立 malloc 的缓冲区，
 * 这样读取归档后即使原始文件被释放也能继续使用。 */
typedef struct {
    char *name;
    uint8_t *data;
    size_t size;
} Member;

/* Members：成员顺序数组，保留输入/归档中的顺序。 */
typedef struct {
    Member *m;
    size_t n;
    size_t cap;
} Members;

/* 追加一个成员；名字与数据都复制一份，调用方可以立即释放原缓冲区。 */
static void members_add(Members *ms, const char *name, const uint8_t *data, size_t size)
{
    Member *m;
    if (ms->n == ms->cap) {
        ms->cap = ms->cap ? ms->cap * 2 : 16;
        ms->m = xrealloc(ms->m, ms->cap * sizeof(*ms->m));
    }
    m = &ms->m[ms->n++];
    m->name = xstrdup(name);
    m->data = xmalloc(size);
    if (size != 0)
        memcpy(m->data, data, size);
    m->size = size;
}

static const char *base_name(const char *p)
{
    const char *s = strrchr(p, '/');
    return s ? s + 1 : p;
}

/* 解析十进制字段：跳过前导空格，读到非数字为止。
 * 用于成员大小（size[10]）等定长字段；成功返回 0 并写入 out。 */
static int parse_decimal(const char *p, size_t n, size_t *out)
{
    size_t v = 0;
    size_t i = 0;
    while (i < n && p[i] == ' ')
        i++;
    if (i == n || !isdigit((unsigned char)p[i]))
        return -1;
    while (i < n && isdigit((unsigned char)p[i])) {
        if (v > (SIZE_MAX - 9) / 10)
            return -1;
        v = v * 10 + (size_t)(p[i] - '0');
        i++;
    }
    *out = v;
    return 0;
}

/* 读取已有归档并解析普通成员。
 * - 文件不存在时直接返回（用于 rcs 首次创建）；
 * - 跳过 "/" 符号索引（本项目不生成/不需要）；
 * - "//" 长名表先记录，后续 "/<offset>" 成员从表中取名字；
 * - 兼容 BSD "#1/<len>" 长名；
 * - 普通短名取头字段前 16 字节，遇到空格或 '/' 结束；
 * - 按 2 字节对齐推进（奇数大小补 1 字节）。 */
static void load_archive(const char *path, Members *ms)
{
    size_t size, off = 8;
    uint8_t *file;
    const char *longtab = NULL;
    size_t longlen = 0;
    struct stat st;

    if (stat(path, &st) != 0)
        return;
    file = read_file(path, &size);
    if (size < 8 || memcmp(file, "!<arch>\n", 8) != 0)
        die("not an ar archive");

    while (off + 60 <= size) {
        const char *h = (const char *)(file + off);
        size_t msize;
        const uint8_t *data;
        char name[512];
        size_t nlen = 0;

        if (h[58] != '`' || h[59] != '\n')
            die("bad member header");
        if (parse_decimal(h + 48, 10, &msize) != 0)
            die("bad member size");
        data = file + off + 60;
        if (msize > size - off - 60)
            die("truncated archive");

        if (h[0] == '/' && h[1] == '/') {
            longtab = (const char *)data;
            longlen = msize;
        } else if (h[0] == '/') {
            /* 符号索引或长名引用 */
            if (isdigit((unsigned char)h[1])) {
                size_t lo = 0;
                if (parse_decimal(h + 1, 15, &lo) != 0)
                    die("bad long name reference");
                if (longtab == NULL || lo >= longlen)
                    die("bad long name reference");
                while (lo < longlen && longtab[lo] != '\n' && nlen + 1 < sizeof(name)) {
                    if (longtab[lo] != '/')
                        name[nlen++] = longtab[lo];
                    lo++;
                }
                name[nlen] = '\0';
                members_add(ms, name, data, msize);
            }
        } else if (h[0] == '#' && h[1] == '1' && h[2] == '/') {
            /* BSD 长名：名字在成员数据开头 */
            size_t n = 0;
            if (parse_decimal(h + 3, 13, &n) != 0 || n > msize || n >= sizeof(name))
                die("bad BSD long name");
            memcpy(name, data, n);
            name[n] = '\0';
            /* 去掉可能的结尾 NUL */
            nlen = strlen(name);
            members_add(ms, name, data + n, msize - n);
        } else {
            size_t i = 0;
            while (i < 16 && h[i] != ' ' && h[i] != '/') {
                name[i] = h[i];
                i++;
            }
            name[i] = '\0';
            if (i > 0)
                members_add(ms, name, data, msize);
        }

        off += 60 + msize;
        if (msize & 1)
            off++;
    }
    free(file);
}

/* 长名表偏移：off[i] == (size_t)-1 表示该成员使用短名，否则是 "//" 表中的偏移。 */
typedef struct {
    size_t len;
    size_t *off;
} LongNames;

/* 写一个定长头字段：字符串不足 n 字节时用空格补齐，不写 NUL。 */
static void wr_field(FILE *f, const char *s, size_t n)
{
    size_t i;
    for (i = 0; i < n && s[i] != '\0'; i++)
        fputc(s[i], f);
    for (; i < n; i++)
        fputc(' ', f);
}

/* 写一个 60 字节成员头：
 *   name[16] mtime[12] uid[6] gid[6] mode[8] size[10] "`\n"
 * 时间/属主固定为 0，mode 固定 100644；size 为十进制字符。 */
static void wr_header(FILE *f, const char *name, size_t size)
{
    char buf[32];
    snprintf(buf, sizeof(buf), "%zu", size);
    wr_field(f, name, 16);
    wr_field(f, "0", 12);
    wr_field(f, "0", 6);
    wr_field(f, "0", 6);
    wr_field(f, "100644", 8);
    wr_field(f, buf, 10);
    fputs("`\n", f);
}

/* 写出归档：
 *   1) 先扫描成员名，决定哪些需要进入 "//" 长名表；
 *   2) 写 "!<arch>\n" 与长名表成员；
 *   3) 逐个写成员头/数据，奇数大小补 1 字节；
 *   4) 写临时文件 "<path>.tmp"，成功后 rename 原子替换。
 * 使用临时文件可避免失败时留下半截归档。 */
static void write_archive(const char *path, Members *ms)
{
    char tmp[4096];
    FILE *f;
    size_t i, longlen = 0;
    LongNames ln;
    size_t maxoff = 0;

    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    f = fopen(tmp, "wb");
    if (f == NULL)
        die("cannot write archive");

    fputs("!<arch>\n", f);

    ln.off = xmalloc(ms->n * sizeof(*ln.off));
    for (i = 0; i < ms->n; i++) {
        size_t n = strlen(ms->m[i].name);
        ln.off[i] = (size_t)-1;
        /* 15 字节以内且无空格可放短名 */
        if (n > 15 || strchr(ms->m[i].name, ' ') != NULL) {
            ln.off[i] = longlen;
            longlen += n + 2;   /* name + "/\n" */
        }
    }
    ln.len = longlen;

    if (longlen != 0) {
        wr_header(f, "//", longlen);
        for (i = 0; i < ms->n; i++) {
            if (ln.off[i] != (size_t)-1) {
                fputs(ms->m[i].name, f);
                fputs("/\n", f);
            }
        }
        if (longlen & 1)
            fputc('\n', f);
    }

    for (i = 0; i < ms->n; i++) {
        char nm[32];
        if (ln.off[i] != (size_t)-1)
            snprintf(nm, sizeof(nm), "/%zu", ln.off[i]);
        else
            snprintf(nm, sizeof(nm), "%s/", ms->m[i].name);
        wr_header(f, nm, ms->m[i].size);
        if (ms->m[i].size != 0)
            fwrite(ms->m[i].data, 1, ms->m[i].size, f);
        if (ms->m[i].size & 1)
            fputc('\n', f);
        if (ln.off[i] != (size_t)-1 && ln.off[i] > maxoff)
            maxoff = ln.off[i];
    }
    (void)maxoff;
    fclose(f);
    if (rename(tmp, path) != 0)
        die("cannot rename archive");
    free(ln.off);
}

/* 参数用法摘要。 */
static void usage(void)
{
    printf("usage: xarch-ar rcs ARCHIVE FILE...\n"
           "       xarch-ar t ARCHIVE\n"
           "       xarch-ar x ARCHIVE [MEMBER...]\n");
}

int main(int argc, char **argv)
{
    const char *mode, *archive;
    Members ms = {0};
    int i;

    if (argc < 3) {
        usage();
        return 1;
    }
    mode = argv[1];
    archive = argv[2];

    /* 模式由第一个参数中的字母决定：
     *   r = 创建/替换/追加（rcs 中的 c/s 当前被忽略）
     *   t = 列出成员
     *   x = 解包（无成员参数时解包全部）
     * 归档路径固定为 argv[2]，其余参数是输入文件或成员名。 */
    if (strchr(mode, 'r') != NULL) {
        /* r：先读入现有归档；同名成员原地替换，新成员追加到末尾。 */
        load_archive(archive, &ms);
        for (i = 3; i < argc; i++) {
            const char *nm = base_name(argv[i]);
            size_t size, k;
            uint8_t *data = read_file(argv[i], &size);
            for (k = 0; k < ms.n; k++) {
                if (strcmp(ms.m[k].name, nm) == 0) {
                    /* 替换：释放旧数据，接管新缓冲区；data 置 NULL 防止下面重复追加/释放 */
                    free(ms.m[k].data);
                    ms.m[k].data = data;
                    ms.m[k].size = size;
                    data = NULL;
                    break;
                }
            }
            if (data != NULL)
                members_add(&ms, nm, data, size);   /* 新成员：members_add 会复制 */
            free(data);
        }
        write_archive(archive, &ms);
        return 0;
    }

    if (strcmp(mode, "t") == 0) {
        /* t：按归档顺序列出成员名。 */
        load_archive(archive, &ms);
        for (i = 0; i < (int)ms.n; i++)
            printf("%s\n", ms.m[i].name);
        return 0;
    }

    if (strcmp(mode, "x") == 0) {
        /* x：按成员名解包到当前目录；未给出成员名时解包全部。
         * 匹配时对用户参数取 basename，允许传入路径。 */
        load_archive(archive, &ms);
        for (i = 0; i < (int)ms.n; i++) {
            int want = (argc == 3);
            int k;
            const char *outname = base_name(ms.m[i].name);
            for (k = 3; k < argc; k++)
                if (strcmp(outname, base_name(argv[k])) == 0)
                    want = 1;
            if (!want)
                continue;
            if (outname[0] == '\0' || strcmp(outname, ".") == 0 ||
                strcmp(outname, "..") == 0)
                die("bad member name");
            {
                FILE *f = fopen(outname, "wb");
                if (f == NULL)
                    die("cannot extract member");
                if (ms.m[i].size != 0)
                    fwrite(ms.m[i].data, 1, ms.m[i].size, f);
                fclose(f);
            }
        }
        return 0;
    }

    usage();
    return 1;
}
