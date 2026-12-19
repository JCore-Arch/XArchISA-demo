/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * xarch 最小 C 运行时（由 xarch-cc1 编译，xarch-sim 提供系统调用）
 *
 * 目标：在“无宿主 libc、无 TLS、无信号、无线程”的前提下，提供足够支撑
 * 本项目样例与自举工具链的 glibc 子集。
 *
 * 覆盖范围：
 *   - errno / strerror（单进程全局 errno）
 *   - ctype（ASCII 语义，不依赖 locale）
 *   - 内存：malloc/calloc/realloc/aligned_alloc/free（2 MiB 静态堆 + bump 分配）
 *   - 字符串：mem* / str* 常用函数
 *   - stdlib：strto*、atoi、abs、getenv、rand/srand、atexit/exit、abort
 *   - stdio：printf 家族（fd / 内存 / FILE*）、fopen/fread/fwrite/fseek 等
 *   - stat 族：用 open + lseek 近似文件大小（模拟器无 fstat）
 *   - 启动：__libc_start_main / __libc_init（与 crt/Scrt1.s 配合）
 *
 * 系统调用约定（由 xarch-sim 实现）：
 *   - 调用号放 a7，参数 a0-a5，返回值 a0；
 *   - 成功返回非负值，失败返回负 errno（例如 -ENOENT）；
 *   - sys_ret() 负责把负 errno 转成 -1 并写入 errno。
 *
 * 明确的非目标/限制：
 *   - 单线程：errno、stdio、atexit 表均为全局状态；
 *   - 无缓冲 stdio：fflush 是空操作，fread/fwrite 直接走 read/write；
 *   - 堆只增不减：free 不回收，realloc 缩小时返回原指针；
 *   - printf 不支持浮点、* 动态宽度、locale、千分位；
 *   - 无 setjmp/longjmp、signal、time、math、locale、宽字符、pthread。
 */

#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <sys/stat.h>

/* ---------------- errno ----------------
 * 单进程、单线程的简化实现：errno 是一个全局 int。
 * __errno_location() 返回其地址，供 <errno.h> 的 errno 宏使用。
 * strerror() 返回静态字符串，不分配内存、不依赖 locale。
 */

static int g_errno;

int *__errno_location(void)
{
    return &g_errno;
}

char *strerror(int errnum)
{
    if (errnum == 0) return "Success";
    if (errnum == EPERM) return "Operation not permitted";
    if (errnum == ENOENT) return "No such file or directory";
    if (errnum == ESRCH) return "No such process";
    if (errnum == EINTR) return "Interrupted system call";
    if (errnum == EIO) return "Input/output error";
    if (errnum == EBADF) return "Bad file descriptor";
    if (errnum == EAGAIN) return "Resource temporarily unavailable";
    if (errnum == ENOMEM) return "Cannot allocate memory";
    if (errnum == EACCES) return "Permission denied";
    if (errnum == EFAULT) return "Bad address";
    if (errnum == EEXIST) return "File exists";
    if (errnum == ENOTDIR) return "Not a directory";
    if (errnum == EISDIR) return "Is a directory";
    if (errnum == EINVAL) return "Invalid argument";
    if (errnum == ENFILE) return "Too many open files in system";
    if (errnum == EMFILE) return "Too many open files";
    if (errnum == ENOSPC) return "No space left on device";
    if (errnum == ESPIPE) return "Illegal seek";
    if (errnum == EPIPE) return "Broken pipe";
    if (errnum == EDOM) return "Numerical argument out of domain";
    if (errnum == ERANGE) return "Numerical result out of range";
    if (errnum == ENOSYS) return "Function not implemented";
    return "Unknown error";
}

/* ---------------- ctype ---------------- */

int isalpha(int c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

int isdigit(int c)
{
    return c >= '0' && c <= '9';
}

int isalnum(int c)
{
    return isalpha(c) || isdigit(c);
}

int isspace(int c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\v' || c == '\f' ||
           c == '\r';
}

int isblank(int c)
{
    return c == ' ' || c == '\t';
}

int isupper(int c)
{
    return c >= 'A' && c <= 'Z';
}

int islower(int c)
{
    return c >= 'a' && c <= 'z';
}

int isxdigit(int c)
{
    return isdigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

int ispunct(int c)
{
    return c > 32 && c < 127 && !isalnum(c) && c != ' ';
}

int isprint(int c)
{
    return c >= 32 && c < 127;
}

int iscntrl(int c)
{
    return (c >= 0 && c < 32) || c == 127;
}

int isgraph(int c)
{
    return c > 32 && c < 127;
}

int tolower(int c)
{
    if (c >= 'A' && c <= 'Z')
        return c + ('a' - 'A');
    return c;
}

int toupper(int c)
{
    if (c >= 'a' && c <= 'z')
        return c - ('a' - 'A');
    return c;
}

/* ---------------- 内存分配 ----------------
 * 模型：2 MiB 静态堆 + 单调 bump 分配器，布局如下：
 *
 *   [MHead (16B)][payload ...]
 *                 ^ 返回给调用者的指针
 *
 * MHead 位于 payload 之前 16 字节，记录 payload 大小与本次分配起点；
 * 返回地址按请求的对齐（默认 16 字节）向上取整。
 *
 * 语义：
 *   - malloc(0) 按 1 字节分配；
 *   - calloc 做乘法溢出检查并清零；
 *   - aligned_alloc 只接受 2 的幂；
 *   - free 不回收（bump）；realloc 缩小时返回原指针，变大时复制旧内容。
 *
 * 因此长期运行或大量分配会耗尽 2 MiB 堆；这是有意的最小实现。
 */

typedef struct {
    unsigned long payload;   /* 调用者请求的字节数（realloc 用它判断是否需要复制） */
    void *base;              /* 本次 bump 的起点；当前仅保留，便于调试/未来回收 */
} MHead;

static char heap[2 << 20];
static unsigned long heap_used;

static void *heap_alloc(unsigned long payload, unsigned long align)
{
    unsigned long raw;
    unsigned long data;
    unsigned long total;
    MHead *h;

    if (align < 8)
        align = 8;
    if (payload > sizeof(heap) || sizeof(heap) - payload < 16 + align)
        return (void *)0;
    total = payload + 16 + align;
    if (total > sizeof(heap) - heap_used)
        return (void *)0;
    raw = (unsigned long)heap + heap_used;
    heap_used += total;
    data = (raw + 16 + align - 1) / align * align;
    h = (MHead *)(data - 16);
    h->payload = payload;
    h->base = (void *)raw;
    return (void *)data;
}

void *malloc(size_t n)
{
    if (n == 0)
        n = 1;
    return heap_alloc(n, 16);
}

void *calloc(size_t nmemb, size_t size)
{
    unsigned long total;
    void *p;
    if (nmemb != 0 && size > (unsigned long)-1 / nmemb) {
        errno = ENOMEM;
        return (void *)0;
    }
    total = nmemb * size;
    p = heap_alloc(total ? total : 1, 16);
    if (p != 0)
        memset(p, 0, total);
    return p;
}

void *aligned_alloc(size_t alignment, size_t size)
{
    if (alignment == 0 || (alignment & (alignment - 1)) != 0) {
        errno = EINVAL;
        return (void *)0;
    }
    return heap_alloc(size ? size : 1, alignment);
}

void free(void *p)
{
    (void)p; /* bump allocator：不回收 */
}

/* realloc 语义（bump 分配器）：
 *   - ptr==NULL 等价 malloc(size)；
 *   - 新尺寸不大于旧尺寸：直接返回原指针（不缩容、不移动）；
 *   - 变大：分配新块并复制旧 payload；旧块不回收。
 * 由于 free 不回收，反复增长会持续消耗 2 MiB 堆。 */
void *realloc(void *ptr, size_t size)
{
    MHead *h;
    void *np;
    unsigned long old;

    if (ptr == 0)
        return malloc(size);
    h = (MHead *)((char *)ptr - 16);
    old = h->payload;
    if (size <= old)
        return ptr;
    np = malloc(size);
    if (np == 0)
        return (void *)0;
    memcpy(np, ptr, old);
    return np;
}

/* ---------------- 字符串 ----------------
 * 全部为字节语义，不依赖 locale；str* 不做越界检查（与 C 标准一致）。
 * memmove 显式处理源/目标重叠；memcpy 不处理重叠。
 */

size_t strlen(const char *s)
{
    size_t n = 0;
    while (s[n])
        n++;
    return n;
}

size_t strnlen(const char *s, size_t maxlen)
{
    size_t n = 0;
    while (n < maxlen && s[n])
        n++;
    return n;
}

void *memcpy(void *d, const void *s, size_t n)
{
    char *dd = d;
    const char *ss = s;
    while (n--)
        *dd++ = *ss++;
    return d;
}

void *memmove(void *d, const void *s, size_t n)
{
    char *dd = d;
    const char *ss = s;
    if (dd < ss) {
        while (n--)
            *dd++ = *ss++;
    } else {
        dd += n;
        ss += n;
        while (n--)
            *--dd = *--ss;
    }
    return d;
}

void *memset(void *d, int c, size_t n)
{
    char *dd = d;
    while (n--)
        *dd++ = (char)c;
    return d;
}

int memcmp(const void *a, const void *b, size_t n)
{
    const unsigned char *x = a;
    const unsigned char *y = b;
    while (n--) {
        if (*x != *y)
            return (int)*x - (int)*y;
        x++;
        y++;
    }
    return 0;
}

void *memchr(const void *s, int c, size_t n)
{
    const unsigned char *p = s;
    while (n--) {
        if (*p == (unsigned char)c)
            return (void *)p;
        p++;
    }
    return (void *)0;
}

void *mempcpy(void *d, const void *s, size_t n)
{
    return (void *)((char *)memcpy(d, s, n) + n);
}

char *strcpy(char *d, const char *s)
{
    char *r = d;
    while ((*d++ = *s++))
        ;
    return r;
}

char *strncpy(char *d, const char *s, size_t n)
{
    size_t i = 0;
    while (i < n && s[i]) {
        d[i] = s[i];
        i++;
    }
    while (i < n)
        d[i++] = '\0';
    return d;
}

char *stpcpy(char *d, const char *s)
{
    while ((*d = *s))
        d++, s++;
    return d;
}

char *stpncpy(char *d, const char *s, size_t n)
{
    size_t i = 0;
    while (i < n && s[i]) {
        d[i] = s[i];
        i++;
    }
    if (i < n) {
        char *r = d + i;
        while (i < n)
            d[i++] = '\0';
        return r;
    }
    return d + n;
}

char *strcat(char *d, const char *s)
{
    strcpy(d + strlen(d), s);
    return d;
}

char *strncat(char *d, const char *s, size_t n)
{
    char *p = d + strlen(d);
    while (n-- && *s)
        *p++ = *s++;
    *p = '\0';
    return d;
}

int strcmp(const char *a, const char *b)
{
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return (unsigned char)*a - (unsigned char)*b;
}

int strncmp(const char *a, const char *b, size_t n)
{
    while (n && *a && *a == *b) {
        a++;
        b++;
        n--;
    }
    if (n == 0)
        return 0;
    return (unsigned char)*a - (unsigned char)*b;
}

char *strchr(const char *s, int c)
{
    char ch = (char)c;
    for (;;) {
        if (*s == ch)
            return (char *)s;
        if (*s == '\0')
            return (char *)0;
        s++;
    }
}

char *strrchr(const char *s, int c)
{
    char ch = (char)c;
    const char *last = (const char *)0;
    for (;;) {
        if (*s == ch)
            last = s;
        if (*s == '\0')
            return (char *)last;
        s++;
    }
}

char *strstr(const char *h, const char *n)
{
    size_t nl;
    if (*n == '\0')
        return (char *)h;
    nl = strlen(n);
    while (*h) {
        if (strncmp(h, n, nl) == 0)
            return (char *)h;
        h++;
    }
    return (char *)0;
}

char *strdup(const char *s)
{
    size_t n = strlen(s) + 1;
    char *p = malloc(n);
    if (p != 0)
        memcpy(p, s, n);
    return p;
}

char *strndup(const char *s, size_t n)
{
    size_t len = strnlen(s, n);
    char *p = malloc(len + 1);
    if (p != 0) {
        memcpy(p, s, len);
        p[len] = '\0';
    }
    return p;
}

size_t strspn(const char *s, const char *accept)
{
    size_t n = 0;
    while (s[n] && strchr(accept, s[n]) != 0)
        n++;
    return n;
}

size_t strcspn(const char *s, const char *reject)
{
    size_t n = 0;
    while (s[n] && strchr(reject, s[n]) == 0)
        n++;
    return n;
}

char *strpbrk(const char *s, const char *accept)
{
    while (*s) {
        if (strchr(accept, *s) != 0)
            return (char *)s;
        s++;
    }
    return (char *)0;
}

int strcasecmp(const char *a, const char *b)
{
    while (*a && tolower((unsigned char)*a) == tolower((unsigned char)*b)) {
        a++;
        b++;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

int strncasecmp(const char *a, const char *b, size_t n)
{
    while (n && *a &&
           tolower((unsigned char)*a) == tolower((unsigned char)*b)) {
        a++;
        b++;
        n--;
    }
    if (n == 0)
        return 0;
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

/* ---------------- stdlib：数值转换 ----------------
 * strtoul_inner() 统一处理：
 *   - 可选正负号；
 *   - base=0 时自动识别 0x/0 前缀，base=16 时接受 0x/0X；
 *   - 溢出时饱和到 ULONG_MAX 并置 ovf（调用方决定是否置 ERANGE）；
 *   - endptr 指向第一个未消费字符；完全没有数字时回退到 nptr。
 * 简化 ABI 中所有整型参数按 64 位传递，因此 strtol/strtoll 共用同一实现。
 */

static int digit_value(int c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'z')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'Z')
        return c - 'A' + 10;
    return -1;
}

static unsigned long strtoul_inner(const char *nptr, char **endptr, int base,
                                   int *negp, int *ovfp)
{
    const char *p = nptr;
    int neg = 0;
    int any = 0;
    unsigned long acc = 0;
    int ovf = 0;

    while (isspace((unsigned char)*p))
        p++;
    if (*p == '+' || *p == '-') {
        neg = (*p == '-');
        p++;
    }
    if (base == 0) {
        if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
            base = 16;
            p += 2;
        } else if (p[0] == '0') {
            base = 8;
        } else {
            base = 10;
        }
    } else if (base == 16) {
        if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X'))
            p += 2;
    }
    if (base < 2 || base > 36) {
        errno = EINVAL;
        *negp = 0;
        *ovfp = 0;
        if (endptr != 0)
            *endptr = (char *)nptr;
        return 0;
    }
    for (;;) {
        int d = digit_value((unsigned char)*p);
        if (d < 0 || d >= base)
            break;
        any = 1;
        if (acc > ((unsigned long)-1 - (unsigned long)d) / (unsigned long)base) {
            ovf = 1;
            acc = (unsigned long)-1;
        } else {
            acc = acc * (unsigned long)base + (unsigned long)d;
        }
        p++;
    }
    if (!any)
        p = nptr;
    if (endptr != 0)
        *endptr = (char *)p;
    *negp = neg;
    *ovfp = ovf;
    return acc;
}

unsigned long strtoul(const char *s, char **endptr, int base)
{
    int neg = 0, ovf = 0;
    unsigned long v = strtoul_inner(s, endptr, base, &neg, &ovf);
    if (ovf)
        errno = ERANGE;
    return neg ? (unsigned long)(-(long)v) : v;
}

long strtol(const char *s, char **endptr, int base)
{
    int neg = 0, ovf = 0;
    unsigned long v = strtoul_inner(s, endptr, base, &neg, &ovf);
    if (ovf) {
        errno = ERANGE;
        return neg ? LONG_MIN : LONG_MAX;
    }
    if (neg) {
        if (v > (unsigned long)LONG_MAX + 1UL) {
            errno = ERANGE;
            return LONG_MIN;
        }
        return -(long)v;
    }
    if (v > (unsigned long)LONG_MAX) {
        errno = ERANGE;
        return LONG_MAX;
    }
    return (long)v;
}

long long strtoll(const char *s, char **endptr, int base)
{
    return (long long)strtol(s, endptr, base);
}

unsigned long long strtoull(const char *s, char **endptr, int base)
{
    return (unsigned long long)strtoul(s, endptr, base);
}

int atoi(const char *s)
{
    return (int)strtol(s, (char **)0, 10);
}

long atol(const char *s)
{
    return strtol(s, (char **)0, 10);
}

long long atoll(const char *s)
{
    return (long long)strtol(s, (char **)0, 10);
}

int abs(int v)
{
    return v < 0 ? -v : v;
}

long labs(long v)
{
    return v < 0 ? -v : v;
}

long long llabs(long long v)
{
    return v < 0 ? -v : v;
}

/* ---------------- 环境、随机数、退出 ----------------
 * environ 由 __libc_start_main -> __libc_init 设置；getenv 线性扫描。
 * rand() 使用 32 位线性同余（LCG），不是密码学安全随机数。
 */

char **environ;

char *getenv(const char *name)
{
    char **e = environ;
    size_t n = strlen(name);
    if (e == 0)
        return (char *)0;
    while (*e != 0) {
        if (strncmp(*e, name, n) == 0 && (*e)[n] == '=')
            return *e + n + 1;
        e++;
    }
    return (char *)0;
}

static unsigned long g_rand_state = 1;

void srand(unsigned int seed)
{
    g_rand_state = seed;
}

int rand(void)
{
    g_rand_state = g_rand_state * 1103515245UL + 12345UL;
    return (int)((g_rand_state >> 16) & 0x7fffffffUL);
}

/* ---------------- atexit / exit ----------------
 * 固定 32 项表，按注册顺序保存、按 LIFO 执行。
 * exit() 先运行所有 atexit 处理器，再调用 _exit(status) 系统调用。
 * abort/_Exit/__assert_fail 直接 _exit，不运行 atexit（与 glibc 语义一致）。
 * __libc_start_main 会把 CRT 的 fini 注册到该表，因此 main 返回或调用 exit()
 * 都会执行 .fini_array 析构函数。
 */

#define XARCH_ATEXIT_MAX 32

typedef void (*atexit_fn_t)(void);
static atexit_fn_t g_atexit[XARCH_ATEXIT_MAX];
static int g_natexit;

int atexit(void (*func)(void))
{
    if (func == NULL || g_natexit >= XARCH_ATEXIT_MAX)
        return -1;
    g_atexit[g_natexit++] = func;
    return 0;
}

void exit(int status)
{
    while (g_natexit > 0)
        g_atexit[--g_natexit]();
    _exit(status);
}

void abort(void)
{
    _exit(134);
}

void _Exit(int status)
{
    _exit(status);
}

void __assert_fail(const char *msg)
{
    write(2, msg, strlen(msg));
    write(2, "\n", 1);
    _exit(134);
}

/* ---------------- 格式化输出 ----------------
 * Out 抽象同时支持两种输出目标：
 *   to_buf=1：写入内存缓冲，最多保留 cap-1 个字符并补 NUL；
 *             但 len 仍统计“完整应写长度”，因此 snprintf 返回 C99 语义的
 *             “本应写入的字符数”（可大于 cap）。
 *   to_buf=0：直接 write(fd,...)，不做用户态缓冲。
 *
 * 支持的转换：%s %c %d %i %u %o %x %X %p %%；标志 - 0 +；宽度；字符串精度。
 * 不支持：%f/%e/%g、* 动态宽度、locale、千分位、位置参数。
 * 长度修饰符 l/h/z/t 会被跳过；整型统一按 64 位读取（简化 ABI 的约定）。
 */

typedef struct {
    char *buf;
    size_t cap;
    size_t len;
    int fd;
    int to_buf;
} Out;

static void out_buf(Out *o, char *buf, size_t cap)
{
    o->buf = buf;
    o->cap = cap;
    o->len = 0;
    o->fd = -1;
    o->to_buf = 1;
}

static void out_fd(Out *o, int fd)
{
    o->buf = (char *)0;
    o->cap = 0;
    o->len = 0;
    o->fd = fd;
    o->to_buf = 0;
}

/* 统一写入入口。
 * 缓冲模式：只复制 cap-1 字节以内的内容（为 NUL 预留 1 字节），
 *           但 len 始终累加 n，用于 snprintf 返回“完整长度”。
 * fd 模式：直接 write；忽略 write 的短写返回值（最小实现假设写成功）。 */
static void out_put(Out *o, const char *s, size_t n)
{
    size_t i;
    if (o->to_buf) {
        for (i = 0; i < n; i++) {
            if (o->len + i + 1 < o->cap)
                o->buf[o->len + i] = s[i];
        }
    } else if (n != 0) {
        write(o->fd, s, n);
    }
    o->len += n;
}

static void out_char(Out *o, int c)
{
    char ch = (char)c;
    out_put(o, &ch, 1);
}

static void out_pad(Out *o, int c, int n)
{
    while (n-- > 0)
        out_char(o, c);
}

/* 无符号整数转换（base 8/10/16），digits 逆序生成后再正序输出。
 * 处理顺序：左对齐空格 -> 负号 -> 零填充 -> 数字 -> 右对齐空格。
 * 负号由调用方通过 neg 传入（v 本身始终是无符号量）。 */
static void out_num(Out *o, unsigned long v, int base, int upper, int width,
                    int zero, int left, int neg)
{
    char tmp[32];
    int n = 0;
    int i;
    int digits = 0;

    if (v == 0)
        tmp[n++] = '0';
    while (v != 0) {
        int d = (int)(v % (unsigned long)base);
        char c;
        if (d < 10)
            c = (char)('0' + d);
        else
            c = (char)((upper ? 'A' : 'a') + d - 10);
        tmp[n++] = c;
        v = v / (unsigned long)base;
    }
    digits = n;
    if (neg)
        digits++;
    if (!left && !zero)
        out_pad(o, ' ', width - digits);
    if (neg)
        out_char(o, '-');
    if (!left && zero)
        out_pad(o, '0', width - digits);
    for (i = n - 1; i >= 0; i--)
        out_char(o, tmp[i]);
    if (left)
        out_pad(o, ' ', width - digits);
}

static void out_str(Out *o, const char *s, int width, int left, int prec)
{
    int len;
    if (s == 0)
        s = "(null)";
    len = (prec >= 0) ? (int)strnlen(s, (size_t)prec) : (int)strlen(s);
    if (!left)
        out_pad(o, ' ', width - len);
    out_put(o, s, (size_t)len);
    if (left)
        out_pad(o, ' ', width - len);
}

/* printf 核心解析循环：逐字符扫描格式串。
 * 每次遇到 '%' 后依次解析：标志（- 0 +）、宽度、精度、长度修饰符、转换字符。
 * 未识别的转换按 C 标准建议原样输出 "%x"（x 为未知字符），不报错。 */
static int fmt_v(Out *o, const char *format, va_list ap)
{
    const char *p = format;
    while (*p) {
        int left = 0;
        int zero = 0;
        int plus = 0;
        int width = 0;
        int prec = -1;
        int lng = 0;

        if (*p != '%') {
            out_char(o, *p);
            p++;
            continue;
        }
        p++;
        if (*p == '%') {
            out_char(o, '%');
            p++;
            continue;
        }
        while (*p == '-' || *p == '0' || *p == '+') {
            if (*p == '-') left = 1;
            else if (*p == '0') zero = 1;
            else plus = 1;
            p++;
        }
        while (*p >= '0' && *p <= '9') {
            width = width * 10 + (*p - '0');
            p++;
        }
        if (*p == '.') {
            p++;
            prec = 0;
            while (*p >= '0' && *p <= '9') {
                prec = prec * 10 + (*p - '0');
                p++;
            }
        }
        while (*p == 'l' || *p == 'h' || *p == 'z' || *p == 't') {
            if (*p == 'l')
                lng = 1;
            p++;
        }
        if (*p == 's') {
            out_str(o, va_arg(ap, char *), width, left, prec);
            p++;
        } else if (*p == 'c') {
            int c = va_arg(ap, int);
            if (!left)
                out_pad(o, ' ', width - 1);
            out_char(o, c);
            if (left)
                out_pad(o, ' ', width - 1);
            p++;
        } else if (*p == 'd' || *p == 'i') {
            long v = va_arg(ap, long);
            int neg = 0;
            unsigned long u;
            if (v < 0) {
                neg = 1;
                u = (unsigned long)(-v);
            } else {
                u = (unsigned long)v;
                if (plus) {
                    /* 简化：正号通过宽度前补 '+' */
                    out_char(o, '+');
                }
            }
            out_num(o, u, 10, 0, width, zero, left, neg);
            p++;
        } else if (*p == 'u') {
            out_num(o, va_arg(ap, unsigned long), 10, 0, width, zero, left, 0);
            p++;
        } else if (*p == 'o') {
            out_num(o, va_arg(ap, unsigned long), 8, 0, width, zero, left, 0);
            p++;
        } else if (*p == 'x') {
            out_num(o, va_arg(ap, unsigned long), 16, 0, width, zero, left, 0);
            p++;
        } else if (*p == 'X') {
            out_num(o, va_arg(ap, unsigned long), 16, 1, width, zero, left, 0);
            p++;
        } else if (*p == 'p') {
            unsigned long u = (unsigned long)va_arg(ap, void *);
            out_put(o, "0x", 2);
            out_num(o, u, 16, 0, 0, 0, 0, 0);
            p++;
        } else if (*p == '\0') {
            break;
        } else {
            out_char(o, '%');
            out_char(o, *p);
            p++;
        }
    }
    return (int)o->len;
}

int vdprintf(int fd, const char *format, va_list ap)
{
    Out o;
    out_fd(&o, fd);
    return fmt_v(&o, format, ap);
}

int vfprintf(FILE *stream, const char *format, va_list ap)
{
    Out o;
    int fd = (stream == 0) ? 1 : stream->fd;
    out_fd(&o, fd);
    return fmt_v(&o, format, ap);
}

int vprintf(const char *format, va_list ap)
{
    return vfprintf(stdout, format, ap);
}

int vsnprintf(char *buf, size_t size, const char *format, va_list ap)
{
    Out o;
    int n;
    out_buf(&o, buf, size);
    n = fmt_v(&o, format, ap);
    if (size > 0) {
        size_t end = o.len < size - 1 ? o.len : size - 1;
        buf[end] = '\0';
    }
    return n;
}

int vsprintf(char *buf, const char *format, va_list ap)
{
    return vsnprintf(buf, (size_t)-1, format, ap);
}

int printf(const char *format, ...)
{
    va_list ap;
    int r;
    va_start(ap, format);
    r = vprintf(format, ap);
    va_end(ap);
    return r;
}

int fprintf(FILE *stream, const char *format, ...)
{
    va_list ap;
    int r;
    va_start(ap, format);
    r = vfprintf(stream, format, ap);
    va_end(ap);
    return r;
}

int dprintf(int fd, const char *format, ...)
{
    va_list ap;
    int r;
    va_start(ap, format);
    r = vdprintf(fd, format, ap);
    va_end(ap);
    return r;
}

int snprintf(char *buf, size_t size, const char *format, ...)
{
    va_list ap;
    int r;
    va_start(ap, format);
    r = vsnprintf(buf, size, format, ap);
    va_end(ap);
    return r;
}

int sprintf(char *buf, const char *format, ...)
{
    va_list ap;
    int r;
    va_start(ap, format);
    r = vsprintf(buf, format, ap);
    va_end(ap);
    return r;
}

/* ---------------- stdio ----------------
 * 无缓冲实现：FILE 只保存 fd/eof/err 三个字段，没有用户态缓冲区。
 *   - fread/fwrite 直接调用 read/write；
 *   - fflush 是空操作；
 *   - fclose 关闭 fd>2 的流并释放 FILE；
 *   - 标准流 stdin/stdout/stderr 由 __libc_init 绑定到 0/1/2。
 */

static FILE g_stdin;
static FILE g_stdout;
static FILE g_stderr;
FILE *stdin;
FILE *stdout;
FILE *stderr;

/* 初始化运行时全局状态：绑定标准流、保存 environ。
 * 由 __libc_start_main 在运行构造函数和 main 之前调用；
 * 也可被自定义启动代码直接调用（自定义极简 crt0 入口）。 */
void __libc_init(char **envp)
{
    g_stdin.fd = 0;
    g_stdin.eof = 0;
    g_stdin.err = 0;
    g_stdout.fd = 1;
    g_stdout.eof = 0;
    g_stdout.err = 0;
    g_stderr.fd = 2;
    g_stderr.eof = 0;
    g_stderr.err = 0;
    stdin = &g_stdin;
    stdout = &g_stdout;
    stderr = &g_stderr;
    environ = envp;
}

/* 系统调用返回值约定：xarch-sim 用负值表示 -errno。
 * 这里统一转换为“-1 + errno”，供上层按 POSIX 语义使用。 */
static int sys_ret(int r)
{
    if (r < 0) {
        errno = -r;
        return -1;
    }
    return r;
}

extern long __sys_getcwd(char *buf, size_t size);

char *getcwd(char *buf, size_t size)
{
    if (buf == 0 || size == 0) {
        errno = EINVAL;
        return (char *)0;
    }
    if (sys_ret((int)__sys_getcwd(buf, size)) < 0)
        return (char *)0;
    return buf;
}

/* 打开文件：把 "r/w/a" 及可选 '+' 映射为 openat 标志。
 * 第四个参数 438 是八进制 0666（rw-rw-rw-），与常见 CRT 的默认 mode 一致。
 * 返回的 FILE 通过 malloc 分配，由 fclose 负责释放。 */
FILE *fopen(const char *path, const char *mode)
{
    int flags;
    int plus = strchr(mode, '+') != 0;
    int fd;
    FILE *f;

    if (mode[0] == 'r')
        flags = plus ? O_RDWR : O_RDONLY;
    else if (mode[0] == 'w')
        flags = (plus ? O_RDWR : O_WRONLY) | O_CREAT | O_TRUNC;
    else if (mode[0] == 'a')
        flags = (plus ? O_RDWR : O_WRONLY) | O_CREAT | O_APPEND;
    else {
        errno = EINVAL;
        return (FILE *)0;
    }
    fd = sys_ret(openat(-100, path, flags, 438));
    if (fd < 0)
        return (FILE *)0;
    f = malloc(sizeof(FILE));
    if (f == 0) {
        close(fd);
        errno = ENOMEM;
        return (FILE *)0;
    }
    f->fd = fd;
    f->eof = 0;
    f->err = 0;
    return f;
}

int fclose(FILE *stream)
{
    if (stream == 0)
        return EOF;
    if (stream->fd > 2)
        close(stream->fd);
    free(stream);
    return 0;
}

int fflush(FILE *stream)
{
    (void)stream;
    return 0;
}

/* ---------------- stat 族 ----------------
 * 仿真器暂无 fstat/newfstatat 系统调用，这里用 open+lseek 获取普通文件大小，
 * 并填充最小的 struct stat 字段（st_size/st_mode/st_nlink/st_blksize/st_blocks）。 */
static int fill_stat_from_fd(int fd, struct stat *buf)
{
    long sz;
    long cur;
    if (buf == 0) {
        errno = EFAULT;
        return -1;
    }
    cur = (long)lseek(fd, 0, SEEK_CUR);
    sz = (long)lseek(fd, 0, SEEK_END);
    if (cur >= 0)
        (void)lseek(fd, cur, SEEK_SET);
    if (sz < 0) {
        errno = EIO;
        return -1;
    }
    memset(buf, 0, sizeof(*buf));
    buf->st_size = sz;
    buf->st_blksize = 512;
    buf->st_blocks = (sz + 511) / 512;
    buf->st_nlink = 1;
    buf->st_mode = S_IFREG | 0644;
    return 0;
}

int stat(const char *path, struct stat *buf)
{
    int fd;
    int r;
    fd = sys_ret(openat(-100, path, O_RDONLY, 0));
    if (fd < 0)
        return -1;
    r = fill_stat_from_fd(fd, buf);
    close(fd);
    return r;
}

int lstat(const char *path, struct stat *buf)
{
    return stat(path, buf);
}

int fstat(int fd, struct stat *buf)
{
    return fill_stat_from_fd(fd, buf);
}

int mkdir(const char *path, mode_t mode)
{
    (void)path;
    (void)mode;
    errno = ENOSYS;
    return -1;
}

int chmod(const char *path, mode_t mode)
{
    (void)path;
    (void)mode;
    errno = ENOSYS;
    return -1;
}

mode_t umask(mode_t mask)
{
    (void)mask;
    return 0;
}

/* 无缓冲读取：一次 read 最多 size*nmemb 字节。
 * 返回“完整 item 数”；不足一个 item 的尾部不计入返回值。
 * 短读（r < total）置 eof，读错误置 err。 */
size_t fread(void *ptr, size_t size, size_t nmemb, FILE *stream)
{
    size_t total;
    int r;
    if (stream == 0 || size == 0 || nmemb == 0)
        return 0;
    total = size * nmemb;
    r = sys_ret(read(stream->fd, ptr, total));
    if (r < 0) {
        stream->err = 1;
        return 0;
    }
    if ((size_t)r < total)
        stream->eof = 1;
    return (size_t)r / size;
}

/* 无缓冲写入：一次 write 写出 size*nmemb 字节，返回完整 item 数。
 * 由于没有用户态缓冲，fwrite 之后数据已经进入内核/模拟器。 */
size_t fwrite(const void *ptr, size_t size, size_t nmemb, FILE *stream)
{
    size_t total;
    int r;
    if (stream == 0 || size == 0 || nmemb == 0)
        return 0;
    total = size * nmemb;
    r = sys_ret(write(stream->fd, ptr, total));
    if (r < 0) {
        stream->err = 1;
        return 0;
    }
    return (size_t)r / size;
}

/* fseek/ftell/rewind 直接映射到 lseek：无缓冲，因此不需要 flush。
 * fseek 成功后清除 eof；失败时把负 errno 转成 errno 并置 err。 */
int fseek(FILE *stream, long offset, int whence)
{
    long r;
    if (stream == 0)
        return -1;
    r = lseek(stream->fd, offset, whence);
    if (r < 0) {
        errno = (int)-r;
        stream->err = 1;
        return -1;
    }
    stream->eof = 0;
    return 0;
}

long ftell(FILE *stream)
{
    if (stream == 0)
        return -1;
    return lseek(stream->fd, 0, SEEK_CUR);
}

void rewind(FILE *stream)
{
    if (stream != 0) {
        lseek(stream->fd, 0, SEEK_SET);
        stream->eof = 0;
        stream->err = 0;
    }
}

int feof(FILE *stream)
{
    return stream != 0 && stream->eof;
}

int ferror(FILE *stream)
{
    return stream != 0 && stream->err;
}

void clearerr(FILE *stream)
{
    if (stream != 0) {
        stream->eof = 0;
        stream->err = 0;
    }
}

int setvbuf(FILE *stream, char *buf, int mode, size_t size)
{
    (void)stream;
    (void)buf;
    (void)mode;
    (void)size;
    return 0;
}

void setbuf(FILE *stream, char *buf)
{
    (void)stream;
    (void)buf;
}

int fputc(int c, FILE *stream)
{
    char ch = (char)c;
    if (stream == 0)
        return EOF;
    if (sys_ret(write(stream->fd, &ch, 1)) < 0) {
        stream->err = 1;
        return EOF;
    }
    return (unsigned char)ch;
}

int putchar(int c)
{
    return fputc(c, stdout);
}

int fgetc(FILE *stream)
{
    unsigned char ch;
    int r;
    if (stream == 0)
        return EOF;
    r = sys_ret(read(stream->fd, &ch, 1));
    if (r <= 0) {
        if (r == 0)
            stream->eof = 1;
        else
            stream->err = 1;
        return EOF;
    }
    return (int)ch;
}

int getchar(void)
{
    return fgetc(stdin);
}

int fputs(const char *s, FILE *stream)
{
    size_t n = strlen(s);
    if (stream == 0)
        return EOF;
    if (sys_ret(write(stream->fd, s, n)) < 0) {
        stream->err = 1;
        return EOF;
    }
    return (int)n;
}

int puts(const char *s)
{
    if (fputs(s, stdout) < 0)
        return EOF;
    if (fputc('\n', stdout) < 0)
        return EOF;
    return 0;
}

/* 逐字节读取直到换行/EOF/容量上限。
 * 与 C 标准一致：最多读 size-1 个字符，始终补 NUL；成功返回 s，失败返回 NULL。
 * 读到换行时保留换行符；容量为 1 时返回空串。 */
char *fgets(char *s, int size, FILE *stream)
{
    int i = 0;
    if (size <= 0)
        return (char *)0;
    while (i < size - 1) {
        int c = fgetc(stream);
        if (c == EOF)
            break;
        s[i++] = (char)c;
        if (c == '\n')
            break;
    }
    if (i == 0)
        return (char *)0;
    s[i] = '\0';
    return s;
}

void perror(const char *s)
{
    if (s != 0 && *s != '\0') {
        fputs(s, stderr);
        fputs(": ", stderr);
    }
    fputs(strerror(errno), stderr);
    fputc('\n', stderr);
}

int remove(const char *path)
{
    return sys_ret(unlinkat(-100, path, 0));
}

int rename(const char *oldpath, const char *newpath)
{
    return sys_ret(renameat(-100, oldpath, -100, newpath));
}

/* ---------------- glibc 风格启动入口 ---------------- */

/*
 * 由 crt/Scrt1.s 的 _start 调用：
 *   __libc_start_main(main, argc, argv, init, fini, rtld_fini, stack_end)
 *
 * 语义与 glibc 对齐：
 *   - 由 argv + argc + 1 推导 envp（本工具链的启动栈布局保证连续）；
 *   - 注册 fini / rtld_fini，交由 exit() 以 LIFO 顺序执行；
 *   - 调用 init（CRT 构造函数）与 main；
 *   - main 返回后调用 exit(rc)，从而保证析构函数与 atexit 处理器执行。
 */
int __libc_start_main(int (*main_fn)(int, char **, char **),
                      int argc, char **argv,
                      void (*init_fn)(void), void (*fini_fn)(void),
                      void (*rtld_fini)(void), void *stack_end)
{
    int rc;

    (void)stack_end;
    if (rtld_fini != NULL)
        (void)atexit(rtld_fini);
    if (fini_fn != NULL)
        (void)atexit(fini_fn);

    {
        char **envp = NULL;
        if (argv != NULL && argc >= 0)
            envp = argv + argc + 1;   /* 启动栈布局保证 envp 紧跟 argv */
        __libc_init(envp);
    }
    if (init_fn != NULL)
        init_fn();

    rc = main_fn(argc, argv, environ);
    exit(rc);
    return rc; /* 不可达 */
}
