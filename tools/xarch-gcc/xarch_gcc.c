/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * xarch_gcc.c — xarch GCC 风格驱动（C17）
 *
 * 职责边界：只做“参数解析 + 子进程编排”，不实现编译/汇编/链接逻辑。
 *   xarch-cc1 : C -> xarch 汇编（-E 时输出预处理结果）
 *   xarch-as  : 汇编 -> ELF64 ET_REL
 *   xarch-ld  : 链接 -> ELF64 ET_EXEC / ET_DYN
 *
 * 支持：
 *   - 阶段控制：-E/-S/-c/-shared
 *   - 预处理：-I/-D/-U/-include/-isystem（内部）、-Wp,-Xpreprocessor
 *   - 依赖：-M/-MM/-MD/-MMD/-MF/-MT/-MQ/-MP
 *   - 链接：-L/-l/-Wl,/-Xlinker/-nostdlib/-nostartfiles/--emulate-riscv
 *   - xarch 专有：--prefix=nop|zero|none、-mno-prefix、-mfactor=0xN|none、-g
 *   - 诊断：-v/-###/--log/--version/-dumpmachine/-print-*
 *
 * 默认链接顺序（除非 -nostdlib/-nostartfiles）：
 *   Scrt1.o crti.o crtbeginS.o <用户目标文件> crtendS.o crtn.o
 *   libminic.o libc.o
 * CRT 源文件按当前 prefix 现场汇编，不依赖预生成的目标文件。
 *
 * 设计要点：
 *   - 子进程通过 Argv + fork/execvp 启动，不拼接 shell 命令串；
 *   - 所有临时文件登记到全局表，由 atexit 统一清理；
 *   - 运行时资源（include/runtime/crt）按驱动所在目录 + 仓库布局查找。
 */

#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include <elf.h>

#include "../common/xarch_log.h"
#include "../common/xarch_version.h"

static const char *g_argv0;

/* 统一错误出口：打印 "xarch-gcc: ..." 后 exit(1)。
 * 临时文件由 atexit(cleanup_temps) 统一清理，因此这里无需手工回滚。 */
static _Noreturn void die(const char *fmt, ...)
{
    va_list ap;
    fprintf(stderr, "xarch-gcc: ");
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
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

/* 取驱动自身所在目录（argv[0] 的 dirname），用于定位 cc1/as/ld 与运行时资源。
 * 不做 realpath：需要同时兼容 tools/bin 与 tools/xarch-gcc 两种运行位置。 */
static void driver_dir(char *buf, size_t n)
{
    const char *slash = strrchr(g_argv0, '/');
    if (slash != NULL) {
        size_t len = (size_t)(slash - g_argv0);
        if (len >= n)
            len = n - 1;
        memcpy(buf, g_argv0, len);
        buf[len] = '\0';
    } else {
        snprintf(buf, n, ".");
    }
}

/* 查找子工具，按以下顺序：
 *   1) -B 指定目录（支持 "dir/" 与 "dir/prefix" 两种拼法）；
 *   2) 驱动同目录；
 *   3) tools/bin（仓库规范输出目录）；
 *   4) ../bin、../<name>/<name>、tools/<name>/<name>；
 *   5) 最后回退为裸名字，交给 execvp 的 PATH 搜索。
 * 返回值由驱动持有，生命周期到进程结束。 */
static char *find_tool(const char *name, const char *B)
{
    char dir[2048];
    char path[8192];

    driver_dir(dir, sizeof(dir));
    if (B != NULL && B[0] != '\0') {
        snprintf(path, sizeof(path), "%s/%s", B, name);
        if (access(path, X_OK) == 0)
            return xstrdup(path);
        snprintf(path, sizeof(path), "%s%s", B, name);
        if (access(path, X_OK) == 0)
            return xstrdup(path);
    }
    /* 若驱动本身位于 tools/bin，则同目录优先。 */
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    if (access(path, X_OK) == 0)
        return xstrdup(path);
    /* 在仓库根目录运行时，tools/bin 是规范输出目录。 */
    snprintf(path, sizeof(path), "tools/bin/%s", name);
    if (access(path, X_OK) == 0)
        return xstrdup(path);
    /* 本驱动位于 tools/xarch-gcc 时：../bin。 */
    snprintf(path, sizeof(path), "%s/../bin/%s", dir, name);
    if (access(path, X_OK) == 0)
        return xstrdup(path);
    snprintf(path, sizeof(path), "%s/../%s/%s", dir, name, name);
    if (access(path, X_OK) == 0)
        return xstrdup(path);
    snprintf(path, sizeof(path), "tools/%s/%s", name, name);
    if (access(path, X_OK) == 0)
        return xstrdup(path);
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    if (access(path, X_OK) == 0)
        return xstrdup(path);
    return xstrdup(name);
}

/* 运行时资源（include/runtime/crt）固定在 tools/xarch-gcc 下。
 * 驱动可能位于 tools/bin（规范安装位置）或 tools/xarch-gcc（兼容符号链接），
 * 因此按“../xarch-gcc → 当前目录 → tools/xarch-gcc → 当前目录相对路径”的顺序查找。 */
static char *find_gcc_resource(const char *rel)
{
    char dir[2048];
    char base[8192];
    char path[16384];

    driver_dir(dir, sizeof(dir));
    /* 1) 驱动位于 tools/xarch-gcc 时的同目录资源 */
    snprintf(path, sizeof(path), "%s/%s", dir, rel);
    if (access(path, R_OK) == 0)
        return xstrdup(path);
    /* 2) 在仓库根目录运行：标准资源目录 */
    snprintf(path, sizeof(path), "tools/xarch-gcc/%s", rel);
    if (access(path, R_OK) == 0)
        return xstrdup(path);
    /* 3) 驱动位于 tools/bin：../xarch-gcc */
    snprintf(base, sizeof(base), "%s/../xarch-gcc", dir);
    if (access(base, R_OK) == 0) {
        snprintf(path, sizeof(path), "%s/%s", base, rel);
        if (access(path, R_OK) == 0)
            return xstrdup(path);
    }
    /* 4) 相对当前目录 */
    snprintf(path, sizeof(path), "%s", rel);
    if (access(path, R_OK) == 0)
        return xstrdup(path);
    return NULL;
}

static char *find_builtin_include(void)
{
    return find_gcc_resource("include");
}

static int has_suffix(const char *s, const char *suf)
{
    size_t n = strlen(s), m = strlen(suf);
    return n >= m && strcmp(s + n - m, suf) == 0;
}

static char *find_runtime(const char *rel)
{
    return find_gcc_resource(rel);
}

static int g_dry_run;

/* -------------------------------------------------------------------------
 * 子进程参数向量（Argv）
 *
 * 设计要点：驱动不再把命令拼成一个字符串交给 system()/shell，而是直接
 * 构造 argv 并 fork/execvp。好处：
 *   1. 路径中的空格、引号、$、* 等不会被 shell 解释，避免注入与转义错误；
 *   2. 不受固定 64 KiB 命令缓冲区限制，参数个数可动态增长；
 *   3. 返回码语义清晰（WIFEXITED/WEXITSTATUS），便于日志与错误定位。
 * ------------------------------------------------------------------------- */
#define ARGV_MAX 4096

typedef struct {
    char *v[ARGV_MAX];
    int n;
} Argv;

static void av_init(Argv *a)
{
    a->n = 0;
    a->v[0] = NULL;
}

static void av_add(Argv *a, const char *s)
{
    if (a->n + 1 >= ARGV_MAX)
        die("too many arguments");
    a->v[a->n++] = (char *)s;
    a->v[a->n] = NULL;
}

/* 追加一个格式化参数；结果由驱动持有，生命周期到进程结束。 */
static void av_addf(Argv *a, const char *fmt, ...)
{
    char buf[4096];
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n < 0)
        die("argument formatting failed");
    if ((size_t)n < sizeof(buf)) {
        av_add(a, xstrdup(buf));
    } else {
        char *p = xmalloc((size_t)n + 1);
        va_start(ap, fmt);
        vsnprintf(p, (size_t)n + 1, fmt, ap);
        va_end(ap);
        av_add(a, p);
    }
}

static void av_add_all(Argv *dst, const Argv *src)
{
    int i;
    for (i = 0; i < src->n; i++)
        av_add(dst, src->v[i]);
}

/* 打印单个参数：含空白/特殊字符时按 shell 单引号形式转义，便于 -### 阅读。 */
static void av_print_arg(const char *s)
{
    const char *p;
    int need = 0;
    for (p = s; *p; p++) {
        if (strchr(" \t'\"\\$*?[]{}()&|;<>", *p) != NULL) {
            need = 1;
            break;
        }
    }
    if (!need) {
        fputs(s, stderr);
        return;
    }
    fputc('\'', stderr);
    for (p = s; *p; p++) {
        if (*p == '\'')
            fputs("'\\''", stderr);
        else
            fputc(*p, stderr);
    }
    fputc('\'', stderr);
}

static void av_print(const Argv *a)
{
    int i;
    for (i = 0; i < a->n; i++) {
        if (i)
            fputc(' ', stderr);
        av_print_arg(a->v[i]);
    }
    fputc('\n', stderr);
}

/* -------------------------------------------------------------------------
 * gcc -v 风格配置横幅
 *
 * GCC 在 -v 时先输出一段固定的配置信息（Target/Configured with/Thread model/
 * gcc version），随后逐条打印实际执行的子命令。这里保持同样的信息结构，
 * 便于脚本和用户按 GCC 的习惯解析。
 * ------------------------------------------------------------------------- */
static void print_config_banner(void)
{
    fprintf(stderr, "Using built-in specs.\n");
    fprintf(stderr, "COLLECT_GCC=%s\n", g_argv0);
    fprintf(stderr, "Target: %s\n", XARCH_TARGET);
    fprintf(stderr, "Configured with: %s\n", XARCH_CONFIGURE);
    fprintf(stderr, "Thread model: %s\n", XARCH_THREAD_MODEL);
    fprintf(stderr, "gcc version %s (xarch)\n", XARCH_FULL_VERSION);
    XLOG("gcc: version=%s target=%s", XARCH_FULL_VERSION, XARCH_TARGET);
}

/* 打印驱动收到的原始选项（对应 GCC 的 COLLECT_GCC_OPTIONS）。 */
static void print_collect_options(int argc, char **argv)
{
    int i;
    fprintf(stderr, "COLLECT_GCC_OPTIONS=");
    for (i = 1; i < argc; i++) {
        if (i > 1)
            fputc(' ', stderr);
        av_print_arg(argv[i]);
    }
    fputc('\n', stderr);
}

/* 执行一个子命令（cc1/as/ld）。
 * - g_dry_run（-###）：只打印 argv，不真正执行；
 * - 否则 fork + execvp，父进程 waitpid 并返回子进程退出码；
 * - exec 失败时子进程打印错误并以 127 退出（与 shell 约定一致）；
 * 返回 -1 表示 fork/waitpid 失败，非零表示子进程失败。 */
static int run_argv(const Argv *a, int verbose)
{
    pid_t pid;
    int st;

    if (g_dry_run) {
        av_print(a);
        return 0;
    }
    if (verbose)
        av_print(a);
    XLOG("gcc: run: %s (%d args)", a->v[0], a->n);
    pid = fork();
    if (pid < 0) {
        XLOG("gcc: fork failed");
        return -1;
    }
    if (pid == 0) {
        execvp(a->v[0], a->v);
        fprintf(stderr, "xarch-gcc: cannot execute %s: %s\n",
                a->v[0], strerror(errno));
        _exit(127);
    }
    if (waitpid(pid, &st, 0) < 0)
        return -1;
    XLOG("gcc: status=%d", st);
    if (WIFEXITED(st))
        return WEXITSTATUS(st);
    return 1;
}

/* -MD/-MMD 时，每个输入若未显式给出 -MF/-MT，则按输出名推导（与 GCC 一致）：
 * 有 -o 时依赖文件为 OUT 的 .d 且目标为 OUT；否则目标为输入基名 .o、依赖文件为 .d。 */
static void replace_ext(const char *path, const char *ext, char *out, size_t n)
{
    const char *slash = strrchr(path, '/');
    const char *dot = strrchr(path, '.');
    size_t len;
    if (dot != NULL && (slash == NULL || dot > slash))
        len = (size_t)(dot - path);
    else
        len = strlen(path);
    if (len + strlen(ext) + 1 > n)
        len = n - strlen(ext) - 1;
    memcpy(out, path, len);
    strcpy(out + len, ext);
}

static void base_name(const char *path, char *out, size_t n, const char *suffix);

/* 把“缺省的 -MF/-MT”直接以 -MF<path> / -MT<target> 形式追加到 argv。
 * cc1 的参数解析同时接受分离形式和紧邻形式，这里用紧邻形式避免临时字符串。 */
static void av_add_dep_extra(Argv *av, const char *in, const char *outpath,
                             const char *dep_file, const char *dep_target)
{
    if (dep_file == NULL) {
        char dpath[4096];
        if (outpath != NULL)
            replace_ext(outpath, ".d", dpath, sizeof(dpath));
        else
            base_name(in, dpath, sizeof(dpath), ".d");
        av_add(av, "-MF");
        av_addf(av, "%s", dpath);
    }
    if (dep_target == NULL) {
        char tpath[4096];
        if (outpath != NULL)
            snprintf(tpath, sizeof(tpath), "%s", outpath);
        else
            base_name(in, tpath, sizeof(tpath), ".o");
        av_add(av, "-MT");
        av_addf(av, "%s", tpath);
    }
}

/* 临时文件登记表：无论正常退出还是 die()，都由 atexit 统一清理，
 * 避免多源编译链接失败时在 /tmp 留下中间 .s/.o。 */
static char **g_temps;
static size_t g_ntemps;
static size_t g_captemps;

static void cleanup_temps(void)
{
    size_t i;
    for (i = 0; i < g_ntemps; i++) {
        if (g_temps[i] != NULL) {
            remove(g_temps[i]);
            free(g_temps[i]);
        }
    }
    free(g_temps);
    g_temps = NULL;
    g_ntemps = g_captemps = 0;
}

/* 登记临时文件：进程退出（正常或 die）时由 cleanup_temps 统一删除。
 * 只登记路径字符串；删除失败不报错（文件可能已被调用方提前 remove）。 */
static void register_temp(const char *path)
{
    if (g_ntemps == g_captemps) {
        g_captemps = g_captemps ? g_captemps * 2 : 32;
        g_temps = xrealloc(g_temps, g_captemps * sizeof(*g_temps));
    }
    g_temps[g_ntemps++] = xstrdup(path);
}

/* 生成 /tmp/xarch-XXXXXX<suffix> 形式的临时路径。
 * 先用 mkstemp 原子创建再立即关闭/删除，避免竞态；真正需要写入时由
 * 后续工具以该路径重新创建。路径会登记到 cleanup_temps。 */
static void make_temp(char *buf, size_t n, const char *suffix)
{
    char tmpl[] = "/tmp/xarch-XXXXXX";
    int fd = mkstemp(tmpl);
    if (fd < 0)
        die("mkstemp failed");
    close(fd);
    remove(tmpl);
    snprintf(buf, n, "%s%s", tmpl, suffix);
    register_temp(buf);
}

/* 取 basename 并替换扩展名：foo/bar.c + ".o" -> bar.o。
 * 结果按 n 截断，保证 NUL 结尾。 */
static void base_name(const char *path, char *out, size_t n, const char *suffix)
{
    const char *slash = strrchr(path, '/');
    const char *base = (slash != NULL) ? slash + 1 : path;
    const char *dot = strrchr(base, '.');
    size_t len = (dot != NULL) ? (size_t)(dot - base) : strlen(base);
    if (len >= n)
        len = n - 1;
    memcpy(out, base, len);
    out[len] = '\0';
    strncat(out, suffix, n - strlen(out) - 1);
}

/* 按 -L 顺序查找 libNAME.a；支持 -l:filename 形式。 */
static char *find_static_lib(const char *name, char **dirs, int ndirs)
{
    char path[4096];
    char file[1024];
    int i;
    if (name[0] == ':') {
        snprintf(file, sizeof(file), "%s", name + 1);
        for (i = 0; i <= ndirs; i++) {
            const char *dir = (i < ndirs) ? dirs[i] : ".";
            snprintf(path, sizeof(path), "%s/%s", dir, file);
            if (access(path, R_OK) == 0)
                return xstrdup(path);
        }
        return NULL;
    }
    /* GNU 默认优先 .so，再 .a。 */
    for (i = 0; i <= ndirs; i++) {
        const char *dir = (i < ndirs) ? dirs[i] : ".";
        snprintf(file, sizeof(file), "lib%s.so", name);
        snprintf(path, sizeof(path), "%s/%s", dir, file);
        if (access(path, R_OK) == 0)
            return xstrdup(path);
    }
    for (i = 0; i <= ndirs; i++) {
        const char *dir = (i < ndirs) ? dirs[i] : ".";
        snprintf(file, sizeof(file), "lib%s.a", name);
        snprintf(path, sizeof(path), "%s/%s", dir, file);
        if (access(path, R_OK) == 0)
            return xstrdup(path);
    }
    return NULL;
}

/* 参数用法摘要：只列出本驱动实际支持的选项，风格与 GCC 对齐。 */
static void usage(void)
{
    printf("usage: xarch-gcc [-S|-c|-E] [-shared] [-o OUT] [-I DIR] [-D NAME[=VAL]] "
           "[-U NAME] [-include FILE] [-x c|assembler|none] "
           "[-M|-MM|-MD|-MMD [-MF FILE] [-MT TGT] [-MP]] "
           "[-L DIR] [-l NAME] [-Wl,OPT] [-Wa,OPT] [-Wp,OPT] [-###] "
           "[-B DIR] [--prefix=nop|zero|none] [-mno-prefix] "
           "[-mfactor=0xN|none] [-g] [--emulate-riscv] [-nostdlib] [-nostartfiles] "
           "[--log FILE] INPUT...\n");
}

/* -MD/-MMD 时，每个输入若未显式给出 -MF/-MT，则按输出名推导（与 GCC 一致）：
 * 有 -o 时依赖文件为 OUT 的 .d 且目标为 OUT；否则目标为输入基名 .o、依赖文件为 .d。 */

int main(int argc, char **argv)
{
    const char *outpath = NULL;
    const char *B = NULL;
    const char *prefix = "nop";
    const char *factor = NULL;
    const char *logpath = NULL;
    int do_S = 0, do_c = 0, do_E = 0, do_shared = 0;
    int emulate = 0, verbose = 0, nostdlib = 0, nostartfiles = 0, debug = 0;
    int dep_mode = 0;         /* 1=-M, 2=-MM, 3=-MD, 4=-MMD */
    int cur_lang = 0;         /* 当前 -x 状态：0=auto, 1=c, 2=assembler, 3=none */
    const char *dep_file = NULL;
    const char *dep_target = NULL;
    int dep_phony = 0;
    const char *force_include = NULL;
    char **ld_extra; int nld = 0;
    char **as_extra; int nas = 0;
    char **cc_extra; int ncc = 0;
    char **inputs;
    int *ilang;
    int ninputs = 0;
    char **incdirs;
    int ninc = 0;
    char **sysincdirs;
    int nsysinc = 0;
    char **defs;
    int ndefs = 0;
    char **undefs;
    int nundefs = 0;
    char **libdirs;
    int nlibdirs = 0;
    char **libnames;
    int nlibnames = 0;
    Argv ccbase;              /* cc1 公共参数（-I/-D/-U/-g/-M...） */
    Argv asbase;              /* 汇编器透传参数（-Wa,...） */
    Argv ldbase;              /* 链接器透传参数（-Wl,...） */
    Argv rtbase;              /* 编译 runtime/libc.c 时使用的 -I 列表 */
    char *cc1, *as_tool, *ld_tool;
    char **objs;
    int *obj_temp;            /* 1 表示该目标文件是驱动生成的临时文件 */
    int nobjs = 0;
    int i;
    size_t ld_cap = (size_t)argc + 4, as_cap = (size_t)argc + 4, cc_cap = (size_t)argc + 4;

    g_argv0 = argv[0];
    inputs = xmalloc(sizeof(char *) * ((size_t)argc + 1));
    ilang = xmalloc(sizeof(int) * ((size_t)argc + 1));
    incdirs = xmalloc(sizeof(char *) * ((size_t)argc + 4));
    sysincdirs = xmalloc(sizeof(char *) * ((size_t)argc + 4));
    defs = xmalloc(sizeof(char *) * ((size_t)argc + 1));
    undefs = xmalloc(sizeof(char *) * ((size_t)argc + 1));
    libdirs = xmalloc(sizeof(char *) * ((size_t)argc + 1));
    libnames = xmalloc(sizeof(char *) * ((size_t)argc + 1));
    ld_extra = xmalloc(sizeof(char *) * ld_cap);
    as_extra = xmalloc(sizeof(char *) * as_cap);
    cc_extra = xmalloc(sizeof(char *) * cc_cap);
    objs = xmalloc(sizeof(char *) * ((size_t)argc + 1));
    obj_temp = xmalloc(sizeof(int) * ((size_t)argc + 1));

    /* ---------------- 阶段 0：解析命令行 ----------------
     * 单遍扫描，把结果收集到独立数组；稍后按 cc1/as/ld 分别组装 argv。
     * 不使用 getopt，便于精确处理 xarch 专有的 --prefix/-mfactor/-Wl 形式。 */
    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "-S") == 0) { do_S = 1; continue; }
        if (strcmp(a, "-shared") == 0) { do_shared = 1; continue; }
        if (strcmp(a, "-c") == 0) { do_c = 1; continue; }
        if (strcmp(a, "-E") == 0) { do_E = 1; continue; }
        if (strcmp(a, "-v") == 0) { verbose = 1; continue; }
        if (strcmp(a, "--emulate-riscv") == 0) { emulate = 1; continue; }
        if (strcmp(a, "-nostdlib") == 0) { nostdlib = 1; continue; }
        if (strcmp(a, "-nostartfiles") == 0) { nostartfiles = 1; continue; }
        if (strcmp(a, "-###") == 0) { g_dry_run = 1; verbose = 1; continue; }
        if (strcmp(a, "-M") == 0) { dep_mode = 1; continue; }
        if (strcmp(a, "-MM") == 0) { dep_mode = 2; continue; }
        if (strcmp(a, "-MD") == 0) { if (dep_mode < 3) dep_mode = 3; continue; }
        if (strcmp(a, "-MMD") == 0) { if (dep_mode < 4) dep_mode = 4; continue; }
        if (strcmp(a, "-MF") == 0 && i + 1 < argc) { dep_file = argv[++i]; continue; }
        if (strcmp(a, "-MT") == 0 && i + 1 < argc) { dep_target = argv[++i]; continue; }
        if (strcmp(a, "-MQ") == 0 && i + 1 < argc) { dep_target = argv[++i]; continue; }
        if (strcmp(a, "-MP") == 0) { dep_phony = 1; continue; }
        if (strcmp(a, "-include") == 0 && i + 1 < argc) { force_include = argv[++i]; continue; }
        if (strcmp(a, "-x") == 0 && i + 1 < argc) {
            const char *v = argv[++i];
            if (strcmp(v, "c") == 0) cur_lang = 1;
            else if (strcmp(v, "assembler") == 0 || strcmp(v, "asm") == 0) cur_lang = 2;
            else if (strcmp(v, "none") == 0) cur_lang = 0;
            else { fprintf(stderr, "xarch-gcc: unsupported -x %s\n", v); return 1; }
            continue;
        }
        if (strcmp(a, "-Wl,") == 0) { continue; }
        if (strncmp(a, "-Wl,", 4) == 0) {
            char *dup = xstrdup(a + 4);
            char *tok = strtok(dup, ",");
            while (tok != NULL) {
                if ((size_t)nld >= ld_cap) {
                    ld_cap *= 2;
                    ld_extra = xrealloc(ld_extra, sizeof(char *) * ld_cap);
                }
                ld_extra[nld++] = tok;
                tok = strtok(NULL, ",");
            }
            continue;
        }
        if (strcmp(a, "-Xlinker") == 0 && i + 1 < argc) {
            if ((size_t)nld >= ld_cap) {
                ld_cap *= 2;
                ld_extra = xrealloc(ld_extra, sizeof(char *) * ld_cap);
            }
            ld_extra[nld++] = argv[++i];
            continue;
        }
        if (strncmp(a, "-Wa,", 4) == 0) {
            char *dup = xstrdup(a + 4);
            char *tok = strtok(dup, ",");
            while (tok != NULL) {
                if ((size_t)nas >= as_cap) {
                    as_cap *= 2;
                    as_extra = xrealloc(as_extra, sizeof(char *) * as_cap);
                }
                as_extra[nas++] = tok;
                tok = strtok(NULL, ",");
            }
            continue;
        }
        if (strncmp(a, "-Wp,", 4) == 0) {
            char *dup = xstrdup(a + 4);
            char *tok = strtok(dup, ",");
            while (tok != NULL) {
                if ((size_t)ncc >= cc_cap) {
                    cc_cap *= 2;
                    cc_extra = xrealloc(cc_extra, sizeof(char *) * cc_cap);
                }
                cc_extra[ncc++] = tok;
                tok = strtok(NULL, ",");
            }
            continue;
        }
        if (strcmp(a, "-Xpreprocessor") == 0 && i + 1 < argc) {
            if ((size_t)ncc >= cc_cap) {
                cc_cap *= 2;
                cc_extra = xrealloc(cc_extra, sizeof(char *) * cc_cap);
            }
            cc_extra[ncc++] = argv[++i];
            continue;
        }
        if (strcmp(a, "-dumpversion") == 0) { printf("%s\n", XARCH_VERSION); return 0; }
        if (strcmp(a, "-dumpfullversion") == 0) { printf("%s\n", XARCH_FULL_VERSION); return 0; }
        if (strncmp(a, "-print-prog-name=", 17) == 0) {
            const char *want = a + 17;
            char *tool;
            if (strncmp(want, "xarch-", 6) == 0 || strchr(want, '/') != NULL) {
                tool = find_tool(want, B);
            } else {
                char nm[256];
                snprintf(nm, sizeof(nm), "xarch-%s", want);
                tool = find_tool(nm, B);
            }
            printf("%s\n", tool ? tool : want);
            return 0;
        }
        if (strncmp(a, "-print-file-name=", 17) == 0) {
            const char *want = a + 17;
            char *found = find_runtime(want);
            printf("%s\n", found ? found : want);
            return 0;
        }
        if (strcmp(a, "-print-search-dirs") == 0) {
            char dir[2048];
            driver_dir(dir, sizeof(dir));
            printf("install: %s/\n", dir);
            printf("programs: =%s\n", dir);
            printf("libraries: =%s/include:%s/runtime:%s/crt\n", dir, dir, dir);
            return 0;
        }
        if (strcmp(a, "-static") == 0 || strcmp(a, "-pipe") == 0)
            continue;
        if (strncmp(a, "-f", 2) == 0 || strncmp(a, "-W", 2) == 0 ||
            strncmp(a, "-std=", 5) == 0 || strncmp(a, "-O", 2) == 0)
            continue;
        if (strcmp(a, "-o") == 0 && i + 1 < argc) { outpath = argv[++i]; continue; }
        if (strcmp(a, "--log") == 0 && i + 1 < argc) { logpath = argv[++i]; continue; }
        if (strcmp(a, "-I") == 0 && i + 1 < argc) { incdirs[ninc++] = argv[++i]; continue; }
        if (strncmp(a, "-I", 2) == 0) { incdirs[ninc++] = (char *)(a + 2); continue; }
        if (strcmp(a, "-D") == 0 && i + 1 < argc) { defs[ndefs++] = argv[++i]; continue; }
        if (strncmp(a, "-D", 2) == 0) { defs[ndefs++] = (char *)(a + 2); continue; }
        if (strcmp(a, "-U") == 0 && i + 1 < argc) { undefs[nundefs++] = argv[++i]; continue; }
        if (strncmp(a, "-U", 2) == 0) { undefs[nundefs++] = (char *)(a + 2); continue; }
        if (strcmp(a, "-B") == 0 && i + 1 < argc) { B = argv[++i]; continue; }
        if (strncmp(a, "-B", 2) == 0) { B = a + 2; continue; }
        if (strcmp(a, "-L") == 0 && i + 1 < argc) { libdirs[nlibdirs++] = argv[++i]; continue; }
        if (strncmp(a, "-L", 2) == 0) { libdirs[nlibdirs++] = (char *)(a + 2); continue; }
        if (strcmp(a, "-l") == 0 && i + 1 < argc) { libnames[nlibnames++] = argv[++i]; continue; }
        if (strncmp(a, "-l", 2) == 0) { libnames[nlibnames++] = (char *)(a + 2); continue; }
        if (strncmp(a, "--prefix=", 9) == 0) { prefix = a + 9; continue; }
        if (strcmp(a, "-mno-prefix") == 0) { prefix = "none"; continue; }
        if (strncmp(a, "-mfactor=", 9) == 0) { factor = a + 9; continue; }
        if (strcmp(a, "--version") == 0) {
            printf("xarch-gcc (xarch-toolchain) %s\n", XARCH_FULL_VERSION);
            return 0;
        }
        if (strcmp(a, "-dumpmachine") == 0) { printf("%s\n", XARCH_TARGET); return 0; }
        if (strcmp(a, "--help") == 0 || strcmp(a, "-h") == 0) { usage(); return 0; }
        if (strcmp(a, "-g") == 0 || strcmp(a, "-gdwarf-5") == 0) { debug = 1; continue; }
        if (strcmp(a, "-std=c17") == 0 || strcmp(a, "-std=gnu17") == 0 ||
            strcmp(a, "-std=c11") == 0 || strncmp(a, "-O", 2) == 0 ||
            strcmp(a, "-Wall") == 0 ||
            strcmp(a, "-Wextra") == 0 || strcmp(a, "-Werror") == 0 ||
            strcmp(a, "-pedantic") == 0)
            continue;
        if (a[0] == '-') {
            fprintf(stderr, "xarch-gcc: unknown option: %s\n", a);
            return 1;
        }
        inputs[ninputs] = (char *)a;
        ilang[ninputs] = cur_lang;
        ninputs++;
    }

    /* 无输入：-v 时对齐 GCC 打印配置横幅；否则打印用法并失败。 */
    if (ninputs == 0) {
        /* 对齐 gcc -v：无输入时打印配置信息并成功退出。 */
        if (verbose && !g_dry_run) {
            print_config_banner();
            print_collect_options(argc, argv);
            return 0;
        }
        usage();
        return 1;
    }

    /* ---------------- 阶段 1：初始化日志/清理钩子与公共参数 ---------------- */
    xlog_open(logpath);
    atexit(xlog_close);
    atexit(cleanup_temps);
    if (verbose && !g_dry_run) {
        print_config_banner();
        print_collect_options(argc, argv);
    }
    if (ninputs > 1 && outpath != NULL && (do_S || do_c || do_E)) {
        fprintf(stderr, "xarch-gcc: -o with multiple inputs is not supported\n");
        return 1;
    }

    {
        char *inc = find_builtin_include();
        if (inc != NULL)
            sysincdirs[nsysinc++] = inc;
    }

    av_init(&ccbase);
    for (i = 0; i < ninc; i++) {
        av_add(&ccbase, "-I");
        av_add(&ccbase, incdirs[i]);
    }
    for (i = 0; i < nsysinc; i++) {
        av_add(&ccbase, "-isystem");
        av_add(&ccbase, sysincdirs[i]);
    }
    for (i = 0; i < ndefs; i++) {
        av_add(&ccbase, "-D");
        av_add(&ccbase, defs[i]);
    }
    for (i = 0; i < nundefs; i++) {
        av_add(&ccbase, "-U");
        av_add(&ccbase, undefs[i]);
    }
    if (factor != NULL)
        av_addf(&ccbase, "-mfactor=%s", factor);
    if (debug)
        av_add(&ccbase, "-g");
    if (dep_mode == 1)
        av_add(&ccbase, "-M");
    else if (dep_mode == 2)
        av_add(&ccbase, "-MM");
    else if (dep_mode == 3)
        av_add(&ccbase, "-MD");
    else if (dep_mode == 4)
        av_add(&ccbase, "-MMD");
    if (dep_target != NULL) {
        av_add(&ccbase, "-MT");
        av_add(&ccbase, dep_target);
    }
    if (dep_file != NULL) {
        av_add(&ccbase, "-MF");
        av_add(&ccbase, dep_file);
    }
    if (dep_phony)
        av_add(&ccbase, "-MP");
    if (force_include != NULL) {
        av_add(&ccbase, "-include");
        av_add(&ccbase, force_include);
    }
    for (i = 0; i < ncc; i++)
        av_add(&ccbase, cc_extra[i]);

    av_init(&asbase);
    for (i = 0; i < nas; i++)
        av_add(&asbase, as_extra[i]);
    av_init(&ldbase);
    for (i = 0; i < nld; i++)
        av_add(&ldbase, ld_extra[i]);
    /* 编译 runtime/libc.c 只用头文件搜索路径，不继承用户 -D/-include。 */
    av_init(&rtbase);
    for (i = 0; i < ninc; i++) {
        av_add(&rtbase, "-I");
        av_add(&rtbase, incdirs[i]);
    }
    for (i = 0; i < nsysinc; i++) {
        av_add(&rtbase, "-I");
        av_add(&rtbase, sysincdirs[i]);
    }

    cc1 = find_tool("xarch-cc1", B);
    as_tool = find_tool("xarch-as", B);
    ld_tool = find_tool("xarch-ld", B);
    XLOG("gcc: cc1=%s as=%s ld=%s prefix=%s factor=%s",
         cc1, as_tool, ld_tool, prefix, factor ? factor : "none");
    for (i = 0; i < ninputs; i++)
        XLOG("gcc: input=%s", inputs[i]);

    /* ---------------- 阶段 2：预处理（-E） ---------------- */
    if (do_E) {
        for (i = 0; i < ninputs; i++) {
            Argv av;
            av_init(&av);
            av_add(&av, cc1);
            av_add(&av, "-E");
            if (outpath != NULL) {
                av_add(&av, "-o");
                av_add(&av, outpath);
            }
            av_add_all(&av, &ccbase);
            if (dep_mode == 3 || dep_mode == 4)
                av_add_dep_extra(&av, inputs[i],
                                 (outpath != NULL && ninputs == 1) ? outpath : NULL,
                                 dep_file, dep_target);
            av_add(&av, inputs[i]);
            if (run_argv(&av, verbose) != 0)
                die("cc1 failed on %s", inputs[i]);
        }
        return 0;
    }

    /* ---------------- 阶段 3：逐输入分类、编译、汇编 ----------------
     * 语言分类：1=C, 2=汇编, 4=.o, 5=.a, 6=.so。
     * -c 只产出 .o；-S 只产出 .s；否则产出临时 .o 并进入链接。 */
    for (i = 0; i < ninputs; i++) {
        const char *in = inputs[i];
        char asm_path[4096];
        char obj_path[4096];
        int l = ilang[i];
        int dep_only = (dep_mode == 1 || dep_mode == 2);

        if (l == 0) {
            if (has_suffix(in, ".o"))
                l = 4;
            else if (has_suffix(in, ".so"))
                l = 6;
            else if (has_suffix(in, ".a"))
                l = 5;
            else if (has_suffix(in, ".s") || has_suffix(in, ".S"))
                l = 2;
            else
                l = 1;
        }

        if (l == 6) {                       /* 共享库：直接参与动态链接 */
            if (!do_c && !dep_only) {
                obj_temp[nobjs] = 0;
                objs[nobjs++] = xstrdup(in);
            }
            continue;
        }
        if (l == 5) {                       /* 静态库：直接参与链接 */
            if (!do_c && !dep_only) {
                obj_temp[nobjs] = 0;
                objs[nobjs++] = xstrdup(in);
            }
            continue;
        }
        if (l == 4) {                       /* 目标文件：直接参与链接 */
            if (!do_c && !dep_only) {
                obj_temp[nobjs] = 0;
                objs[nobjs++] = xstrdup(in);
            }
            continue;
        }
        if (l == 2) {                       /* 汇编源文件 */
            Argv av;
            if (dep_only)
                continue;
            if (do_c) {
                if (outpath != NULL && ninputs == 1)
                    snprintf(obj_path, sizeof(obj_path), "%s", outpath);
                else
                    base_name(in, obj_path, sizeof(obj_path), ".o");
            } else {
                make_temp(obj_path, sizeof(obj_path), ".o");
            }
            av_init(&av);
            av_add(&av, as_tool);
            av_addf(&av, "--prefix=%s", prefix);
            av_add(&av, "-o");
            av_add(&av, obj_path);
            av_add_all(&av, &asbase);
            av_add(&av, in);
            if (run_argv(&av, verbose) != 0)
                die("assembler failed on %s", in);
            if (!do_c) {
                obj_temp[nobjs] = 1;
                objs[nobjs++] = xstrdup(obj_path);
            }
            continue;
        }

        /* C 源文件 */
        if (dep_only) {                     /* -M/-MM：只输出依赖 */
            Argv av;
            av_init(&av);
            av_add(&av, cc1);
            av_add_all(&av, &ccbase);
            if (dep_file == NULL && outpath != NULL && ninputs == 1)
                av_addf(&av, "-MF%s", outpath);
            av_add(&av, in);
            if (run_argv(&av, verbose) != 0)
                die("cc1 failed on %s", in);
            continue;
        }

        if (do_S) {
            if (outpath != NULL && ninputs == 1)
                snprintf(asm_path, sizeof(asm_path), "%s", outpath);
            else
                base_name(in, asm_path, sizeof(asm_path), ".s");
        } else if (do_c) {
            make_temp(asm_path, sizeof(asm_path), ".s");
            if (outpath != NULL && ninputs == 1)
                snprintf(obj_path, sizeof(obj_path), "%s", outpath);
            else
                base_name(in, obj_path, sizeof(obj_path), ".o");
        } else {
            make_temp(asm_path, sizeof(asm_path), ".s");
            make_temp(obj_path, sizeof(obj_path), ".o");
        }

        {
            Argv av;
            av_init(&av);
            av_add(&av, cc1);
            av_add(&av, "-o");
            av_add(&av, asm_path);
            av_add_all(&av, &ccbase);
            if (dep_mode == 3 || dep_mode == 4)
                av_add_dep_extra(&av, in,
                                 (outpath != NULL && ninputs == 1) ? outpath : NULL,
                                 dep_file, dep_target);
            av_add(&av, in);
            if (run_argv(&av, verbose) != 0)
                die("cc1 failed on %s", in);
        }

        if (do_S)
            continue;

        {
            Argv av;
            av_init(&av);
            av_add(&av, as_tool);
            av_addf(&av, "--prefix=%s", prefix);
            av_add(&av, "-o");
            av_add(&av, obj_path);
            av_add_all(&av, &asbase);
            av_add(&av, asm_path);
            if (run_argv(&av, verbose) != 0)
                die("assembler failed on %s", in);
        }

        if (!do_c)
            remove(asm_path);
        if (!do_c) {
            obj_temp[nobjs] = 1;
            objs[nobjs++] = xstrdup(obj_path);
        }
    }

    if (dep_mode == 1 || dep_mode == 2)
        return 0;

    if (do_S || do_c)
        return 0;

    /* ---------------- 阶段 4：链接 ---------------- */
    /* -shared：标准 ET_DYN 共享对象（无 CRT；未定义符号需自行提供）。 */
    if (do_shared) {
        Argv av;
        char soname[1024];
        if (nobjs == 0)
            die("no objects to put into shared object");
        if (nlibnames != 0)
            die("-shared with -l is not supported yet");
        if (outpath == NULL)
            outpath = "a.out";
        {
            const char *slash = strrchr(outpath, '/');
            snprintf(soname, sizeof(soname), "%s", slash ? slash + 1 : outpath);
        }
        av_init(&av);
        av_add(&av, ld_tool);
        av_add(&av, "--base");
        av_add(&av, "0x80000");
        av_add(&av, "--shared");
        av_add(&av, "--soname");
        av_add(&av, soname);
        if (emulate)
            av_add(&av, "--emulate-riscv");
        av_add_all(&av, &ldbase);
        av_add(&av, "-o");
        av_add(&av, outpath);
        for (i = 0; i < nobjs; i++)
            av_add(&av, objs[i]);
        if (run_argv(&av, verbose) != 0)
            die("linker failed (shared)");
        XLOG("gcc: shared output=%s objects=%d", outpath, nobjs);
        return 0;
    }

    /* 4b. 解析 -lNAME：优先 libNAME.so，其次 libNAME.a（GNU 习惯）。 */
    /* -lNAME -> libNAME.a；按 -L 顺序再查当前目录。 */
    for (i = 0; i < nlibnames; i++) {
        char *lib = find_static_lib(libnames[i], libdirs, nlibdirs);
        if (lib == NULL)
            die("library not found: -l%s", libnames[i]);
        XLOG("gcc: library=%s", lib);
        obj_temp[nobjs] = 0;
        objs[nobjs++] = lib;
    }

    /* 4c. 默认输出名。 */
    if (outpath == NULL)
        outpath = "a.out";

    /* 4d. 组装 CRT/运行时并调用链接器：
     *   - 正常路径：现场汇编 crt/ 目录下的 .s 文件，顺序 Scrt1/crti/crtbeginS/.../crtendS/crtn；
     *   - 找不到 CRT 时退回临时 crt0（仍调用 __libc_start_main）；
     *   - 链接 libminic.o（syscall 桩）与 libc.o（C 运行时）。 */
    {
        char crt0_s[4096], crt0_o[4096];
        char lib_o[4096];
        char libc_s[4096], libc_o[4096];
        char crt_o[5][4096];
        int have_crt0 = 0, have_lib = 0, have_libc = 0, have_crt = 0;
        static const char *const crt_srcs[5] = {
            "crt/Scrt1.s", "crt/crti.s", "crt/crtbeginS.s",
            "crt/crtendS.s", "crt/crtn.s"
        };

        crt0_s[0] = crt0_o[0] = '\0';
        lib_o[0] = '\0';
        libc_s[0] = libc_o[0] = '\0';

        if (!nostdlib && !nostartfiles) {
            int k;
            int ok = 1;
            for (k = 0; k < 5; k++) {
                crt_o[k][0] = '\0';
                if (find_runtime(crt_srcs[k]) == NULL) {
                    ok = 0;
                    break;
                }
            }
            if (ok) {
                for (k = 0; k < 5; k++) {
                    char *src = find_runtime(crt_srcs[k]);
                    Argv av;
                    make_temp(crt_o[k], sizeof(crt_o[k]), ".o");
                    av_init(&av);
                    av_add(&av, as_tool);
                    av_addf(&av, "--prefix=%s", prefix);
                    av_add(&av, "-o");
                    av_add(&av, crt_o[k]);
                    av_add_all(&av, &asbase);
                    av_add(&av, src);
                    if (run_argv(&av, verbose) != 0)
                        die("assembler failed (crt)");
                    free(src);
                }
                have_crt = 1;
            }
        }

        if (!nostdlib) {
            char *rt;
            if (!have_crt) {
                make_temp(crt0_s, sizeof(crt0_s), ".s");
                make_temp(crt0_o, sizeof(crt0_o), ".o");
                {
                    FILE *f = fopen(crt0_s, "wb");
                    if (f == NULL)
                        die("cannot write crt0");
                    fputs("\t.text\n\t.globl _start\n_start:\n"
                          "\tfac(0x0012) mv s0, sp\n"
                          "\tfac(0x0012) mv t0, a0\n"
                          "\tfac(0x0012) mv t1, a1\n"
                          "\tfac(0x0012) la a0, main\n"
                          "\tfac(0x0012) mv a1, t0\n"
                          "\tfac(0x0012) mv a2, t1\n"
                          "\tfac(0x0012) li a3, 0\n"
                          "\tfac(0x0012) li a4, 0\n"
                          "\tfac(0x0012) li a5, 0\n"
                          "\tfac(0x0012) mv a6, s0\n"
                          "\tfac(0x0012) call __libc_start_main\n"
                          "\tfac(0x0012) li a7, 93\n"
                          "\tfac(0x0012) ecall\n", f);
                    fclose(f);
                }
                {
                    Argv av;
                    av_init(&av);
                    av_add(&av, as_tool);
                    av_addf(&av, "--prefix=%s", prefix);
                    av_add(&av, "-o");
                    av_add(&av, crt0_o);
                    av_add_all(&av, &asbase);
                    av_add(&av, crt0_s);
                    if (run_argv(&av, verbose) != 0)
                        die("assembler failed (crt0)");
                }
                have_crt0 = 1;
            }

            rt = find_runtime("runtime/libminic.s");
            if (rt == NULL)
                die("runtime libminic.s not found");
            make_temp(lib_o, sizeof(lib_o), ".o");
            {
                Argv av;
                av_init(&av);
                av_add(&av, as_tool);
                av_addf(&av, "--prefix=%s", prefix);
                av_add(&av, "-o");
                av_add(&av, lib_o);
                av_add_all(&av, &asbase);
                av_add(&av, rt);
                if (run_argv(&av, verbose) != 0)
                    die("assembler failed (libminic)");
            }
            have_lib = 1;

            {
                char *libc_src = find_runtime("runtime/libc.c");
                if (libc_src == NULL)
                    die("runtime libc.c not found");
                make_temp(libc_s, sizeof(libc_s), ".s");
                make_temp(libc_o, sizeof(libc_o), ".o");
                {
                    Argv av;
                    av_init(&av);
                    av_add(&av, cc1);
                    av_add(&av, "-o");
                    av_add(&av, libc_s);
                    av_add_all(&av, &rtbase);
                    av_add(&av, libc_src);
                    if (run_argv(&av, verbose) != 0)
                        die("cc1 failed (libc)");
                }
                {
                    Argv av;
                    av_init(&av);
                    av_add(&av, as_tool);
                    av_addf(&av, "--prefix=%s", prefix);
                    av_add(&av, "-o");
                    av_add(&av, libc_o);
                    av_add_all(&av, &asbase);
                    av_add(&av, libc_s);
                    if (run_argv(&av, verbose) != 0)
                        die("assembler failed (libc)");
                }
                have_libc = 1;
            }
        }

        {
            Argv av;
            av_init(&av);
            av_add(&av, ld_tool);
            av_add(&av, "--base");
            av_add(&av, "0x10000");
            av_add(&av, "-e");
            av_add(&av, "_start");
            if (emulate)
                av_add(&av, "--emulate-riscv");
            av_add_all(&av, &ldbase);
            av_add(&av, "-o");
            av_add(&av, outpath);
            if (have_crt) {
                av_add(&av, crt_o[0]);
                av_add(&av, crt_o[1]);
                av_add(&av, crt_o[2]);
            } else if (have_crt0) {
                av_add(&av, crt0_o);
            }
            for (i = 0; i < nobjs; i++)
                av_add(&av, objs[i]);
            if (have_lib)
                av_add(&av, lib_o);
            if (have_libc)
                av_add(&av, libc_o);
            if (have_crt) {
                av_add(&av, crt_o[3]);
                av_add(&av, crt_o[4]);
            }
            if (run_argv(&av, verbose) != 0)
                die("linker failed");
        }
        XLOG("gcc: output=%s", outpath);

        if (have_crt0) {
            remove(crt0_s);
            remove(crt0_o);
        }
        if (have_crt) {
            int k;
            for (k = 0; k < 5; k++)
                if (crt_o[k][0] != '\0')
                    remove(crt_o[k]);
        }
        if (have_lib)
            remove(lib_o);
        if (have_libc) {
            remove(libc_s);
            remove(libc_o);
        }
        /* 清理每个输入源文件生成的临时 .o；用户显式传入的 .o 保留。 */
        for (i = 0; i < nobjs; i++)
            if (obj_temp[i])
                remove(objs[i]);
    }

    return 0;
}
