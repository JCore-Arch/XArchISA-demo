/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * xarch_cc1.c — xarch C17 子集编译器（C17 实现）
 *
 * 编译管道：
 *   源文件 -> 预处理（宏/条件/包含）-> 词法 -> 递归下降解析 + AST
 *          -> 代码生成（RV64I+M 汇编、栈式求值）-> 可选 DWARF v5
 *   上层 xarch-gcc 驱动再调用 xarch-as / xarch-ld 完成汇编与链接。
 *
 * 支持：
 *   - 预处理：#define/#undef/#ifdef/#ifndef/#if/#else/#elif/#endif/#include、
 *             #error/#line、函数式宏、-I/-D/-U/-include/-M*
 *   - 类型：void/_Bool/char/short/int/long（含 unsigned/signed）、指针、数组、
 *           函数、typedef、struct/union/enum；位域显式拒绝
 *   - 语句：块、if/else、while、for、do-while、return、break、continue、声明
 *   - 表达式：整数运算/比较/逻辑/位运算、赋值与复合赋值、++/--、三目、逗号、
 *             函数调用、函数指针、数组下标、取地址/解引用、sizeof、强制转换
 *   - 变长参数、__attribute__((constructor/destructor))
 *   - 代码生成：RV64I + M，LP64 调用约定（前 8 参数 a0-a7，其余上栈）
 *   - DWARF v5：.debug_info/.debug_abbrev/.debug_str/.debug_line
 *
 * 已知限制：
 *   - 无浮点、switch/case、goto、静态局部变量；
 *   - 不支持多维数组与局部数组初始化（仅字符串初始化）；
 *   - 结构体/联合体按值传参和返回不支持；
 *   - -O* 仅接受不优化。
 *
 */

#define _POSIX_C_SOURCE 200809L

#include <ctype.h>
#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "../common/xarch_log.h"
#include "../common/xarch_version.h"

/* ---------------- 基础 ----------------
 * 统一错误出口、xmalloc 系、可增长 Buf、整文件读取、前缀判断。
 * 所有编译阶段共享这些无状态工具。
 */

static void report_token(void);

static _Noreturn void error(const char *fmt, ...)
{
    va_list ap;
    fprintf(stderr, "xarch-gcc: ");
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    report_token();
    fputc('\n', stderr);
    exit(1);
}

static void *xmalloc(size_t n)
{
    void *p = malloc(n ? n : 1);
    if (p == NULL)
        error("out of memory");
    return p;
}

static void *xrealloc(void *p, size_t n)
{
    void *q = realloc(p, n ? n : 1);
    if (q == NULL)
        error("out of memory");
    return q;
}

static char *xstrdup(const char *s)
{
    size_t n = strlen(s) + 1;
    char *p = xmalloc(n);
    memcpy(p, s, n);
    return p;
}

static char *xstrndup(const char *s, size_t n)
{
    char *p = xmalloc(n + 1);
    memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

typedef struct {
    char *p;
    size_t len;
    size_t cap;
} Buf;

static void buf_init(Buf *b) { b->p = NULL; b->len = 0; b->cap = 0; }

static void buf_reserve(Buf *b, size_t need)
{
    size_t cap;
    if (need <= b->cap)
        return;
    cap = b->cap ? b->cap : 256;
    while (cap < need)
        cap *= 2;
    b->p = xrealloc(b->p, cap);
    b->cap = cap;
}

static void buf_put(Buf *b, const char *s, size_t n)
{
    buf_reserve(b, b->len + n + 1);
    memcpy(b->p + b->len, s, n);
    b->len += n;
    b->p[b->len] = '\0';
}

static void buf_puts(Buf *b, const char *s) { buf_put(b, s, strlen(s)); }
static void buf_byte(Buf *b, char c) { buf_put(b, &c, 1); }

static char *read_file(const char *path)
{
    FILE *f = fopen(path, "rb");
    long sz;
    char *p;
    if (f == NULL)
        error("cannot open %s: %s", path, strerror(errno));
    if (fseek(f, 0, SEEK_END) != 0)
        error("seek failed: %s", path);
    sz = ftell(f);
    if (sz < 0)
        error("ftell failed: %s", path);
    if (fseek(f, 0, SEEK_SET) != 0)
        error("seek failed: %s", path);
    p = xmalloc((size_t)sz + 1);
    if (sz > 0 && fread(p, 1, (size_t)sz, f) != (size_t)sz)
        error("read failed: %s", path);
    p[sz] = '\0';
    fclose(f);
    return p;
}

static int starts_with(const char *s, const char *prefix)
{
    return strncmp(s, prefix, strlen(prefix)) == 0;
}

/* ---------------- 类型 ----------------
 * Type 是编译期类型描述：kind/size/align/is_unsigned，以及指针/数组/函数/结构体
 * 的附加字段。基础类型是全局单例；struct/union/enum 通过 tag 表按名字查找。
 * LP64：char=1、short=2、int=4、long/指针=8。
 */

typedef enum {
    TY_VOID, TY_BOOL, TY_CHAR, TY_SHORT, TY_INT, TY_LONG,
    TY_PTR, TY_ARRAY, TY_FUNC, TY_STRUCT, TY_UNION
} TypeKind;

typedef struct Type Type;

typedef struct Member Member;
struct Member {
    char *name;
    Type *ty;
    size_t offset;
    Member *next;
};

struct Type {
    TypeKind kind;
    size_t size;
    size_t align;
    int is_unsigned;
    Type *base;
    size_t array_len;
    Type *ret;
    Type **params;
    char **param_names;
    int nparams;
    int is_variadic;
    int is_union;
    int is_complete;
    Member *members;
    Type *tag_next;
    char *tag_name;
};

static Type *ty_void, *ty_bool, *ty_char, *ty_schar, *ty_uchar;
static Type *ty_short, *ty_ushort;
static Type *ty_int, *ty_uint, *ty_long, *ty_ulong;

static Type *new_type(TypeKind k, size_t size, size_t align, int uns)
{
    Type *t = xmalloc(sizeof(*t));
    memset(t, 0, sizeof(*t));
    t->kind = k;
    t->size = size;
    t->align = align;
    t->is_unsigned = uns;
    return t;
}

static void init_types(void)
{
    ty_void = new_type(TY_VOID, 1, 1, 0);
    ty_bool = new_type(TY_BOOL, 1, 1, 1);
    ty_char = new_type(TY_CHAR, 1, 1, 1);   /* 项目默认 char 无符号 */
    ty_schar = new_type(TY_CHAR, 1, 1, 0);  /* signed char 显式有符号 */
    ty_uchar = new_type(TY_CHAR, 1, 1, 1);
    ty_short = new_type(TY_SHORT, 2, 2, 0);
    ty_ushort = new_type(TY_SHORT, 2, 2, 1);
    ty_int = new_type(TY_INT, 4, 4, 0);
    ty_uint = new_type(TY_INT, 4, 4, 1);
    ty_long = new_type(TY_LONG, 8, 8, 0);
    ty_ulong = new_type(TY_LONG, 8, 8, 1);
}

typedef struct EnumConst EnumConst;
struct EnumConst {
    char *name;
    int64_t val;
    EnumConst *next;
};

static Type *g_tags;
static EnumConst *g_enum_consts;

/* ---------------- 调用 ABI 常量 ----------------
 * LP64 约定：前 8 个整型/指针参数通过 a0-a7 传递，其余按 8 字节槽位
 * 从低地址到高地址放在调用者栈上。集中定义可避免 gen_call/gen_function
 * 各写一份寄存器表而出现不一致。 */
#define XARCH_ARG_REGS 8
#define XARCH_MAX_ARGS 32
static const char *const g_argregs[XARCH_ARG_REGS] = {
    "a0", "a1", "a2", "a3", "a4", "a5", "a6", "a7"
};

static size_t align_up_size(size_t n, size_t a)
{
    if (a == 0)
        return n;
    return (n + a - 1) / a * a;
}

static Type *find_tag(const char *name)
{
    Type *t;
    for (t = g_tags; t; t = t->tag_next) {
        if (t->tag_name != NULL && strcmp(t->tag_name, name) == 0)
            return t;
    }
    return NULL;
}

static Type *new_tag(const char *name, int is_union)
{
    Type *t = find_tag(name);
    if (t != NULL)
        return t;
    t = new_type(is_union ? TY_UNION : TY_STRUCT, 0, 1, 0);
    t->is_union = is_union;
    t->tag_name = xstrdup(name);
    t->tag_next = g_tags;
    g_tags = t;
    return t;
}

static void member_add(Type *ty, const char *name, Type *mty)
{
    Member *m = xmalloc(sizeof(*m));
    size_t off;
    m->name = xstrdup(name);
    m->ty = mty;
    if (ty->is_union) {
        off = 0;
        if (mty->size > ty->size)
            ty->size = mty->size;
    } else {
        off = align_up_size(ty->size, mty->align);
        ty->size = off + mty->size;
    }
    if (mty->align > ty->align)
        ty->align = mty->align;
    m->offset = off;
    m->next = ty->members;
    ty->members = m;
}

static Member *find_member(Type *ty, const char *name)
{
    Member *m;
    if (ty == NULL || (ty->kind != TY_STRUCT && ty->kind != TY_UNION))
        return NULL;
    for (m = ty->members; m; m = m->next) {
        if (strcmp(m->name, name) == 0)
            return m;
    }
    return NULL;
}

static int64_t find_enum_const(const char *name, int *ok)
{
    EnumConst *e;
    for (e = g_enum_consts; e; e = e->next) {
        if (strcmp(e->name, name) == 0) {
            *ok = 1;
            return e->val;
        }
    }
    *ok = 0;
    return 0;
}

static void add_enum_const(const char *name, int64_t val)
{
    EnumConst *e = xmalloc(sizeof(*e));
    e->name = xstrdup(name);
    e->val = val;
    e->next = g_enum_consts;
    g_enum_consts = e;
}

static Type *ptr_to(Type *base)
{
    Type *t = new_type(TY_PTR, 8, 8, 1);
    t->base = base;
    return t;
}

static Type *array_of(Type *base, size_t len)
{
    Type *t = new_type(TY_ARRAY, base->size * len, base->align, 0);
    t->base = base;
    t->array_len = len;
    return t;
}

static Type *func_type(Type *ret, Type **params, char **names, int n, int variadic)
{
    Type *t = new_type(TY_FUNC, 1, 1, 0);
    t->ret = ret;
    t->params = params;
    t->param_names = names;
    t->nparams = n;
    t->is_variadic = variadic;
    return t;
}

static int is_integer(Type *t)
{
    return t->kind == TY_BOOL || t->kind == TY_CHAR || t->kind == TY_SHORT ||
           t->kind == TY_INT || t->kind == TY_LONG;
}

static int is_ptr(Type *t) { return t->kind == TY_PTR || t->kind == TY_ARRAY; }

static Type *base_type(Type *t)
{
    if (t->kind == TY_ARRAY || t->kind == TY_PTR)
        return t->base;
    return t;
}

/* ---------------- 词法 ----------------
 * Token 是单链表；kind 为单字符或 TK_* 枚举。tokenize 处理：
 *   - #line 行标记（重置 g_src_line）；
 *   - 空白/换行（维护行号）；
 *   - 标识符/关键字、数字（十进制/0x/0 前缀）、字符串与字符字面量；
 *   - 多字符运算符与复合赋值。
 */

enum {
    TK_IDENT = 256, TK_NUM, TK_STR, TK_EOF,
    TK_EQ, TK_NE, TK_LE, TK_GE, TK_SHL, TK_SHR, TK_ANDAND, TK_OROR,
    TK_INC, TK_DEC, TK_ARROW, TK_ELLIPSIS,
    TK_ADDEQ, TK_SUBEQ, TK_MULEQ, TK_DIVEQ, TK_MODEQ,
    TK_ANDEQ, TK_OREQ, TK_XOREQ, TK_SHLEQ, TK_SHREQ,
    TK_RETURN, TK_IF, TK_ELSE, TK_FOR, TK_WHILE, TK_DO,
    TK_INT, TK_CHAR, TK_LONG, TK_SHORT, TK_VOID, TK_UNSIGNED, TK_SIGNED,
    TK_BOOL, TK_SIZEOF, TK_STATIC, TK_EXTERN, TK_TYPEDEF, TK_CONST,
    TK_VOLATILE, TK_BREAK, TK_CONTINUE, TK_SWITCH, TK_CASE, TK_DEFAULT,
    TK_GOTO, TK_STRUCT, TK_UNION, TK_ENUM, TK_AUTO, TK_REGISTER,
    TK_INLINE, TK_RESTRICT
};

typedef struct Token Token;
struct Token {
    int kind;
    Token *next;
    int64_t val;
    char *str;
    int line;
};
static int g_src_line = 1;

static Token *new_token(int kind, Token *cur)
{
    Token *t = xmalloc(sizeof(*t));
    memset(t, 0, sizeof(*t));
    t->kind = kind;
    t->line = g_src_line;
    if (cur)
        cur->next = t;
    return t;
}

static const struct { const char *name; int kind; } g_keywords[] = {
    {"return", TK_RETURN}, {"if", TK_IF}, {"else", TK_ELSE},
    {"for", TK_FOR}, {"while", TK_WHILE}, {"do", TK_DO},
    {"int", TK_INT}, {"char", TK_CHAR}, {"long", TK_LONG},
    {"short", TK_SHORT}, {"void", TK_VOID}, {"unsigned", TK_UNSIGNED},
    {"signed", TK_SIGNED}, {"_Bool", TK_BOOL}, {"sizeof", TK_SIZEOF},
    {"static", TK_STATIC}, {"extern", TK_EXTERN}, {"typedef", TK_TYPEDEF},
    {"const", TK_CONST}, {"volatile", TK_VOLATILE}, {"break", TK_BREAK},
    {"continue", TK_CONTINUE}, {"switch", TK_SWITCH}, {"case", TK_CASE},
    {"default", TK_DEFAULT}, {"goto", TK_GOTO}, {"struct", TK_STRUCT},
    {"union", TK_UNION}, {"enum", TK_ENUM}, {"auto", TK_AUTO},
    {"register", TK_REGISTER}, {"inline", TK_INLINE}, {"restrict", TK_RESTRICT}
};

static int lookup_keyword(const char *s, size_t n)
{
    size_t i;
    for (i = 0; i < sizeof(g_keywords) / sizeof(g_keywords[0]); i++) {
        if (strlen(g_keywords[i].name) == n &&
            strncmp(g_keywords[i].name, s, n) == 0)
            return g_keywords[i].kind;
    }
    return TK_IDENT;
}

static int hexval(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* 词法扫描：把预处理后的文本切成 Token 链表。
 * 处理 #line 行标记、空白/换行、标识符/关键字、整数（0x/0 前缀）、
 * 字符串/字符字面量、多字符运算符；注释应已在预处理阶段剥离。 */
static Token *tokenize(char *p)
{
    Token head;
    Token *cur = &head;
    memset(&head, 0, sizeof(head));

    while (*p) {
        if (p[0] == '#' && strncmp(p, "#line", 5) == 0) {
            /* 预处理行标记：#line N "file"：重置源行号并跳过该行 */
            char *end = NULL;
            long n;
            p += 5;
            n = strtol(p, &end, 10);
            if (end != p && n > 0)
                g_src_line = (int)n;
            p = (end != NULL) ? end : p;
            while (*p && *p != '\n')
                p++;
            if (*p == '\n')
                p++;
            continue;
        }
        if (isspace((unsigned char)*p)) {
            if (*p == '\n')
                g_src_line++;
            p++;
            continue;
        }
        if (p[0] == '/' && p[1] == '/') {
            while (*p && *p != '\n')
                p++;
            continue;
        }
        if (p[0] == '/' && p[1] == '*') {
            p += 2;
            while (*p && !(p[0] == '*' && p[1] == '/'))
                p++;
            if (*p)
                p += 2;
            continue;
        }
        if (isalpha((unsigned char)*p) || *p == '_') {
            char *q = p;
            char *idname;
            while (isalnum((unsigned char)*p) || *p == '_')
                p++;
            idname = xstrndup(q, (size_t)(p - q));
            if (strcmp(idname, "__attribute__") == 0) {
                const char *a = p;
                const char *inner = NULL;
                size_t ilen = 0;
                int depth = 0;
                while (*a == ' ' || *a == '\t' || *a == '\n')
                    a++;
                if (*a == '(') {
                    const char *start = a;
                    do {
                        if (*a == '(')
                            depth++;
                        else if (*a == ')')
                            depth--;
                        a++;
                    } while (*a && depth > 0);
                    if (depth == 0 && a - start >= 2) {
                        inner = start + 1;
                        ilen = (size_t)(a - start - 2);
                    }
                }
                free(idname);
                p = (char *)a;
                if (inner != NULL) {
                    char *body = xstrndup(inner, ilen);
                    if (strstr(body, "constructor") != NULL) {
                        Token *t = new_token(TK_IDENT, cur);
                        t->str = xstrdup("__xarch_ctor_attr__");
                        cur = t;
                    }
                    if (strstr(body, "destructor") != NULL) {
                        Token *t = new_token(TK_IDENT, cur);
                        t->str = xstrdup("__xarch_dtor_attr__");
                        cur = t;
                    }
                    free(body);
                }
                continue;
            }
            {
                Token *t = new_token(TK_IDENT, cur);
                t->str = idname;
                t->kind = lookup_keyword(q, (size_t)(p - q));
                cur = t;
            }
            continue;
        }
        if (isdigit((unsigned char)*p)) {
            char *q = p;
            char *end = NULL;
            long long v;
            errno = 0;
            v = strtoll(p, &end, 0);
            if (errno == ERANGE) {
                /* 0x8000000000000000 这类合法的无符号 64 位字面量 */
                unsigned long long uv;
                errno = 0;
                uv = strtoull(p, &end, 0);
                if (errno != 0 || end == q)
                    error("bad number: %s", q);
                v = (long long)uv;
            }
            if (end == q || errno != 0)
                error("bad number: %s", q);
            while (*end == 'u' || *end == 'U' || *end == 'l' || *end == 'L')
                end++;
            {
                Token *t = new_token(TK_NUM, cur);
                t->val = (int64_t)v;
                cur = t;
            }
            p = end;
            continue;
        }
        if (*p == '\'') {
            int64_t v = 0;
            p++;
            if (*p == '\\') {
                p++;
                switch (*p) {
                case 'n': v = '\n'; p++; break;
                case 't': v = '\t'; p++; break;
                case 'r': v = '\r'; p++; break;
                case 'f': v = '\f'; p++; break;
                case 'v': v = '\v'; p++; break;
                case 'b': v = '\b'; p++; break;
                case 'a': v = '\a'; p++; break;
                case 'e': v = 27; p++; break;
                case '0': v = 0; p++; break;
                case '\\': v = '\\'; p++; break;
                case '\'': v = '\''; p++; break;
                case 'x': {
                    int h = 0;
                    p++;
                    while (hexval((unsigned char)*p) >= 0) {
                        h = h * 16 + hexval((unsigned char)*p);
                        p++;
                    }
                    v = h;
                    break;
                }
                default: v = (unsigned char)*p++; break;
                }
            } else {
                v = (unsigned char)*p++;
            }
            if (*p != '\'')
                error("unterminated character literal");
            p++;
            {
                Token *t = new_token(TK_NUM, cur);
                t->val = v;
                cur = t;
            }
            continue;
        }
        if (*p == '"') {
            Buf b;
            buf_init(&b);
            for (;;) {
                p++;
                while (*p && *p != '"') {
                    char ch = *p++;
                    if (ch == '\\') {
                        ch = *p++;
                        switch (ch) {
                        case 'n': ch = '\n'; break;
                        case 't': ch = '\t'; break;
                        case 'r': ch = '\r'; break;
                        case 'f': ch = '\f'; break;
                        case 'v': ch = '\v'; break;
                        case 'b': ch = '\b'; break;
                        case 'a': ch = '\a'; break;
                        case 'e': ch = 27; break;
                        case '0': ch = '\0'; break;
                        case '\\': ch = '\\'; break;
                        case '"': ch = '"'; break;
                        case 'x': {
                            int h = 0;
                            while (hexval((unsigned char)*p) >= 0) {
                                h = h * 16 + hexval((unsigned char)*p);
                                p++;
                            }
                            ch = (char)h;
                            break;
                        }
                        default: break;
                        }
                    }
                    buf_put(&b, &ch, 1);
                }
                if (*p != '"')
                    error("unterminated string literal");
                p++;
                {
                    char *save = p;
                    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')
                        p++;
                    if (*p == '"')
                        continue;
                    p = save;
                }
                break;
            }
            buf_put(&b, "", 0);
            {
                Token *t = new_token(TK_STR, cur);
                t->str = b.p;
                cur = t;
            }
            continue;
        }
        {
            static const struct { const char *s; int k; } ops[] = {
                {"<<=", TK_SHLEQ}, {">>=", TK_SHREQ}, {"...", TK_ELLIPSIS},
                {"==", TK_EQ}, {"!=", TK_NE}, {"<=", TK_LE}, {">=", TK_GE},
                {"<<", TK_SHL}, {">>", TK_SHR}, {"&&", TK_ANDAND},
                {"||", TK_OROR}, {"++", TK_INC}, {"--", TK_DEC},
                {"->", TK_ARROW}, {"+=", TK_ADDEQ}, {"-=", TK_SUBEQ},
                {"*=", TK_MULEQ}, {"/=", TK_DIVEQ}, {"%=", TK_MODEQ},
                {"&=", TK_ANDEQ}, {"|=", TK_OREQ}, {"^=", TK_XOREQ}
            };
            size_t i;
            int matched = 0;
            for (i = 0; i < sizeof(ops) / sizeof(ops[0]); i++) {
                size_t n = strlen(ops[i].s);
                if (strncmp(p, ops[i].s, n) == 0) {
                    cur = new_token(ops[i].k, cur);
                    p += n;
                    matched = 1;
                    break;
                }
            }
            if (matched)
                continue;
        }
        {
            int c = (unsigned char)*p++;
            cur = new_token(c, cur);
            if (c == 0)
                break;
        }
    }
    cur->next = new_token(TK_EOF, NULL);
    return head.next;
}

/* ---------------- 预处理器 ----------------
 * 简化但可用的 C 预处理器：
 *   - 宏：对象式/函数式、#undef、参数替换与递归展开（带深度限制）；
 *   - 条件：#ifdef/#ifndef/#if/#elif/#else/#endif；
 *   - 包含：#include "..."、#include <...>、-I/-isystem；
 *   - 其他：#line、#error、内置 __LINE__/__FILE__；
 *   - 注释剥离与续行拼接在 pp_file 中处理。
 * 输出是一段已展开的文本，交给 tokenize。
 */

typedef struct Macro Macro;
struct Macro {
    char *name;
    char *body;
    int is_func;
    int is_variadic;
    char **params;
    int nparams;
    Macro *next;
};

static Macro *g_macros;

static Macro *macro_find(const char *name)
{
    Macro *m;
    for (m = g_macros; m; m = m->next) {
        if (strcmp(m->name, name) == 0)
            return m;
    }
    return NULL;
}

static void macro_reset(Macro *m)
{
    int i;
    free(m->body);
    for (i = 0; i < m->nparams; i++)
        free(m->params[i]);
    free(m->params);
    m->params = NULL;
    m->nparams = 0;
    m->is_func = 0;
    m->is_variadic = 0;
}

static void macro_define(const char *name, const char *body)
{
    Macro *m = macro_find(name);
    if (m == NULL) {
        m = xmalloc(sizeof(*m));
        memset(m, 0, sizeof(*m));
        m->name = xstrdup(name);
        m->next = g_macros;
        g_macros = m;
    } else {
        macro_reset(m);
    }
    m->body = xstrdup(body ? body : "");
}

static void macro_define_func(const char *name, char **params, int nparams,
                              int variadic, const char *body)
{
    Macro *m = macro_find(name);
    int i;
    if (m == NULL) {
        m = xmalloc(sizeof(*m));
        memset(m, 0, sizeof(*m));
        m->name = xstrdup(name);
        m->next = g_macros;
        g_macros = m;
    } else {
        macro_reset(m);
    }
    m->is_func = 1;
    m->is_variadic = variadic;
    m->nparams = nparams;
    m->params = xmalloc(sizeof(char *) * (size_t)(nparams ? nparams : 1));
    for (i = 0; i < nparams; i++)
        m->params[i] = xstrdup(params[i]);
    m->body = xstrdup(body ? body : "");
}

static void macro_undef(const char *name)
{
    Macro **pp = &g_macros;
    while (*pp) {
        if (strcmp((*pp)->name, name) == 0) {
            Macro *m = *pp;
            *pp = m->next;
            macro_reset(m);
            free(m->name);
            free(m);
            return;
        }
        pp = &(*pp)->next;
    }
}

typedef struct {
    char **dirs;
    int ndirs;
    char **sysdirs;      /* -isystem：系统头文件目录（-MM/-MMD 不输出） */
    int nsysdirs;
} IncludePath;

/* ---------------- 依赖收集（-M/-MM/-MD/-MMD） ----------------
 * 在预处理过程中记录实际打开的 include 文件；-MM/-MMD 通过
 * g_dep_exclude_system 排除 -isystem 目录下的系统头。
 */

static char **g_dep_files;
static int g_dep_n;
static int g_dep_cap;
static int g_dep_exclude_system;   /* -MM/-MMD */

static void dep_add(const char *path)
{
    int i;
    for (i = 0; i < g_dep_n; i++)
        if (strcmp(g_dep_files[i], path) == 0)
            return;
    if (g_dep_n == g_dep_cap) {
        g_dep_cap = g_dep_cap ? g_dep_cap * 2 : 16;
        g_dep_files = xrealloc(g_dep_files, sizeof(char *) * (size_t)g_dep_cap);
    }
    g_dep_files[g_dep_n++] = xstrdup(path);
}

static char *splice_path(const char *dir, const char *name)
{
    Buf b;
    if (strcmp(dir, ".") == 0)
        return xstrdup(name);
    buf_init(&b);
    buf_puts(&b, dir);
    if (b.len > 0 && b.p[b.len - 1] != '/')
        buf_puts(&b, "/");
    buf_puts(&b, name);
    return b.p;
}

static char *find_include(const char *name, const char *cur_path, int angled,
                          IncludePath *inc)
{
    int i;
    char *p;
    if (!angled && cur_path != NULL) {
        const char *slash = strrchr(cur_path, '/');
        char *dir = (slash != NULL) ? xstrndup(cur_path, (size_t)(slash - cur_path))
                                    : xstrdup(".");
        p = splice_path(dir, name);
        free(dir);
        if (access(p, R_OK) == 0)
            return p;
        free(p);
    }
    for (i = 0; i < inc->ndirs; i++) {
        p = splice_path(inc->dirs[i], name);
        if (access(p, R_OK) == 0)
            return p;
        free(p);
    }
    for (i = 0; i < inc->nsysdirs; i++) {
        p = splice_path(inc->sysdirs[i], name);
        if (access(p, R_OK) == 0)
            return p;
        free(p);
    }
    return NULL;
}

static int is_system_header(const char *path, IncludePath *inc)
{
    int i;
    size_t n;
    for (i = 0; i < inc->nsysdirs; i++) {
        n = strlen(inc->sysdirs[i]);
        if (strncmp(path, inc->sysdirs[i], n) == 0 &&
            (path[n] == '/' || path[n] == '\0'))
            return 1;
    }
    return 0;
}

static char *expand_line(const char *s, int depth);

static int pp_ident_start(int c)
{
    return isalpha((unsigned char)c) || c == '_';
}

static int pp_ident_char(int c)
{
    return isalnum((unsigned char)c) || c == '_';
}

static char *pp_trim_dup(const char *s, size_t n)
{
    while (n > 0 && (*s == ' ' || *s == '\t'))
        s++, n--;
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t'))
        n--;
    return xstrndup(s, n);
}

static void pp_add_arg(char ***args, int *n, int *cap, char *s)
{
    if (*n == *cap) {
        *cap = *cap ? *cap * 2 : 8;
        *args = xrealloc(*args, sizeof(char *) * (size_t)*cap);
    }
    (*args)[(*n)++] = s;
}

/* p 指向 '(' 之后，返回指向匹配的 ')' 之后的指针 */
static const char *pp_collect_args(const char *p, char ***out, int *outn)
{
    Buf cur;
    char **args = NULL;
    int n = 0, cap = 0;
    int depth = 0;

    buf_init(&cur);
    while (*p) {
        if (*p == '"' || *p == '\'') {
            char q = *p;
            buf_byte(&cur, *p++);
            while (*p && *p != q) {
                if (*p == '\\' && p[1])
                    buf_byte(&cur, *p++);
                buf_byte(&cur, *p++);
            }
            if (*p)
                buf_byte(&cur, *p++);
            continue;
        }
        if (*p == '(') {
            depth++;
            buf_byte(&cur, *p++);
            continue;
        }
        if (*p == ')') {
            if (depth == 0) {
                p++;
                if (cur.len > 0 || n > 0)
                    pp_add_arg(&args, &n, &cap,
                               pp_trim_dup((const char *)cur.p, cur.len));
                break;
            }
            depth--;
            buf_byte(&cur, *p++);
            continue;
        }
        if (*p == ',' && depth == 0) {
            pp_add_arg(&args, &n, &cap,
                       pp_trim_dup((const char *)cur.p, cur.len));
            buf_init(&cur);
            p++;
            continue;
        }
        buf_byte(&cur, *p++);
    }
    free(cur.p);
    *out = args;
    *outn = n;
    return p;
}

static char *pp_substitute(const Macro *m, char **args, int nargs)
{
    Buf b;
    const char *p = m->body;
    buf_init(&b);
    while (*p) {
        if (*p == '"' || *p == '\'') {
            char q = *p;
            buf_byte(&b, *p++);
            while (*p && *p != q) {
                if (*p == '\\' && p[1])
                    buf_byte(&b, *p++);
                buf_byte(&b, *p++);
            }
            if (*p)
                buf_byte(&b, *p++);
            continue;
        }
        if (pp_ident_start((unsigned char)*p)) {
            const char *q = p;
            char *name;
            int i;
            int idx = -1;
            while (pp_ident_char((unsigned char)*p))
                p++;
            name = xstrndup(q, (size_t)(p - q));
            for (i = 0; i < m->nparams; i++) {
                if (strcmp(m->params[i], name) == 0) {
                    idx = i;
                    break;
                }
            }
            if (idx >= 0) {
                buf_puts(&b, idx < nargs ? args[idx] : "");
            } else if (m->is_variadic && strcmp(name, "__VA_ARGS__") == 0) {
                for (i = m->nparams; i < nargs; i++) {
                    if (i > m->nparams)
                        buf_puts(&b, ", ");
                    buf_puts(&b, args[i]);
                }
            } else {
                buf_puts(&b, name);
            }
            free(name);
            continue;
        }
        buf_byte(&b, *p++);
    }
    buf_puts(&b, "");
    return b.p;
}

static char *expand_line(const char *s, int depth)
{
    Buf b;
    const char *p = s;
    if (depth > 32)
        error("macro expansion too deep");
    buf_init(&b);
    while (*p) {
        if (*p == '"' || *p == '\'') {
            char q = *p;
            buf_put(&b, p, 1);
            p++;
            while (*p && *p != q) {
                if (*p == '\\' && p[1]) {
                    buf_put(&b, p, 1);
                    p++;
                }
                buf_put(&b, p, 1);
                p++;
            }
            if (*p) {
                buf_put(&b, p, 1);
                p++;
            }
            continue;
        }
        if (isalpha((unsigned char)*p) || *p == '_') {
            const char *q = p;
            char *name;
            Macro *m;
            while (isalnum((unsigned char)*p) || *p == '_')
                p++;
            name = xstrndup(q, (size_t)(p - q));
            m = macro_find(name);
            if (m != NULL && m->is_func) {
                const char *a = p;
                while (*a == ' ' || *a == '\t')
                    a++;
                if (*a == '(') {
                    char **args = NULL;
                    int nargs = 0;
                    char *sub;
                    char *ex;
                    p = pp_collect_args(a + 1, &args, &nargs);
                    sub = pp_substitute(m, args, nargs);
                    ex = expand_line(sub, depth + 1);
                    buf_puts(&b, ex);
                    free(ex);
                    free(sub);
                    while (nargs > 0)
                        free(args[--nargs]);
                    free(args);
                    free(name);
                    continue;
                }
            }
            if (m != NULL) {
                char *sub = expand_line(m->body, depth + 1);
                buf_puts(&b, sub);
                free(sub);
            } else {
                buf_puts(&b, name);
            }
            free(name);
            continue;
        }
        buf_put(&b, p, 1);
        p++;
    }
    buf_puts(&b, "");
    return b.p;
}

static void pp_file(const char *path, const char *src, IncludePath *inc, Buf *out, int depth);

/* 替换 __LINE__ / __FILE__（字符串/字符字面量内不替换）。 */
static char *subst_builtins(const char *s, int lineno, const char *path)
{
    Buf b;
    const char *p = s;
    buf_init(&b);
    while (*p) {
        if (*p == '"' || *p == '\'') {
            char q = *p;
            buf_byte(&b, *p++);
            while (*p && *p != q) {
                if (*p == '\\' && p[1])
                    buf_byte(&b, *p++);
                buf_byte(&b, *p++);
            }
            if (*p)
                buf_byte(&b, *p++);
            continue;
        }
        if (isalpha((unsigned char)*p) || *p == '_') {
            const char *q = p;
            char *name;
            while (isalnum((unsigned char)*p) || *p == '_')
                p++;
            name = xstrndup(q, (size_t)(p - q));
            if (strcmp(name, "__LINE__") == 0) {
                char num[32];
                snprintf(num, sizeof(num), "%d", lineno);
                buf_puts(&b, num);
            } else if (strcmp(name, "__FILE__") == 0) {
                buf_puts(&b, "\"");
                buf_puts(&b, path ? path : "");
                buf_puts(&b, "\"");
            } else {
                buf_puts(&b, name);
            }
            free(name);
            continue;
        }
        buf_byte(&b, *p++);
    }
    buf_puts(&b, "");
    return b.p;
}

static void pp_strip_comments(char *s, int *in_block)
{
    char *r = s;
    char *w = s;
    while (*r) {
        if (*in_block) {
            if (r[0] == '*' && r[1] == '/') {
                r += 2;
                *in_block = 0;
                *w++ = ' ';
            } else {
                r++;
            }
            continue;
        }
        if (r[0] == '"' || r[0] == '\'') {
            char q = *r;
            *w++ = *r++;
            while (*r && *r != q) {
                if (*r == '\\' && r[1])
                    *w++ = *r++;
                *w++ = *r++;
            }
            if (*r)
                *w++ = *r++;
            continue;
        }
        if (r[0] == '/' && r[1] == '/')
            break;
        if (r[0] == '/' && r[1] == '*') {
            r += 2;
            *in_block = 1;
            *w++ = ' ';
            continue;
        }
        *w++ = *r++;
    }
    *w = '\0';
}

static int pp_paren_balance(const char *s)
{
    int depth = 0;
    const char *p = s;
    while (*p) {
        if (*p == '"' || *p == '\'') {
            char q = *p++;
            while (*p && *p != q) {
                if (*p == '\\' && p[1])
                    p++;
                p++;
            }
            if (*p)
                p++;
            continue;
        }
        if (p[0] == '/' && p[1] == '/')
            break;
        if (*p == '(')
            depth++;
        else if (*p == ')')
            depth--;
        p++;
    }
    return depth;
}

/* 预处理一个文件：逐行处理条件编译、宏、包含、#line/#error，
 * 并把展开后的文本追加到 out。深度限制用于防止递归包含。
 * 同时把打开的 include 记录到依赖列表（-M 系列）。 */
static void pp_file(const char *path, const char *src, IncludePath *inc, Buf *out, int depth)
{
    const char *p = src;
    int cond_stack[64];
    int cond_top = 0;
    int active = 1;
    int lineno = 1;
    int block_comment = 0;

    if (depth > 32)
        error("include nesting too deep");

    if (depth == 0 || !(g_dep_exclude_system && is_system_header(path, inc)))
        dep_add(path);

    /* 让词法器知道当前文件的行号（#include 后返回主文件时也要恢复） */
    {
        char lmark[4096];
        int n = snprintf(lmark, sizeof(lmark), "#line 1 \"%s\"\n", path);
        if (n > 0)
            buf_put(out, lmark, (size_t)n < sizeof(lmark) ? (size_t)n : sizeof(lmark) - 1);
    }
    {
    int expected = 1;   /* 下一条输出行应具有的源行号 */

    while (*p) {
        const char *line = p;
        char *linebuf;
        char *q;
        int cur_line = lineno++;

        /* 合并反斜杠续行：C 翻译阶段 2 会删除 "\\\n"。
         * 这样多行宏定义（如 x15 的 xlog_info）作为一条逻辑行处理，
         * 同时 lineno 仍按物理行推进，保证 #line 与调试行号正确。 */
        {
            Buf jb;
            const char *ls = line;
            buf_init(&jb);
            for (;;) {
                const char *le = ls;
                size_t seg;
                while (*le && *le != '\n')
                    le++;
                seg = (size_t)(le - ls);
                if (seg > 0 && ls[seg - 1] == '\r')
                    seg--;
                if (seg > 0 && ls[seg - 1] == '\\') {
                    buf_put(&jb, ls, seg - 1);
                    if (*le == '\n') {
                        ls = le + 1;
                        lineno++;
                        continue;
                    }
                    ls = le;   /* EOF 处续行：推进到字符串末尾，避免重复处理 */
                    break;
                }
                buf_put(&jb, ls, seg);
                if (*le == '\n')
                    ls = le + 1;
                else
                    ls = le;   /* 最后一行没有换行符 */
                break;
            }
            p = ls;
            linebuf = (jb.p != NULL) ? jb.p : xstrdup("");
        }
        q = linebuf;
        while (*q == ' ' || *q == '\t')
            q++;

        if (*q == '#') {
            char *d = q + 1;
            char *arg;
            while (*d == ' ' || *d == '\t')
                d++;
            arg = d;
            while (*arg && *arg != ' ' && *arg != '\t')
                arg++;
            if (*arg) {
                *arg++ = '\0';
                while (*arg == ' ' || *arg == '\t')
                    arg++;
            }
            /* XARCH_PP_DEBUG=1：诊断条件编译嵌套（不影响正常编译）。 */
            if (getenv("XARCH_PP_DEBUG") != NULL)
                fprintf(stderr, "pp %s:%d #%s top=%d active=%d\n",
                        path, cur_line, d, cond_top, active);
            if (strcmp(d, "define") == 0) {
                if (active) {
                    char *sig = arg;
                    char *n = sig;
                    int depth_paren = 0;
                    char *body;
                    char *lp;
                    while (*n && (depth_paren > 0 ||
                                  (*n != ' ' && *n != '\t'))) {
                        if (*n == '(')
                            depth_paren++;
                        else if (*n == ')' && depth_paren > 0)
                            depth_paren--;
                        n++;
                    }
                    body = (*n) ? n + 1 : n;
                    if (*n)
                        *n = '\0';
                    while (*body == ' ' || *body == '\t')
                        body++;
                    lp = strchr(sig, '(');
                    if (lp != NULL) {
                        char *rp = strrchr(sig, ')');
                        char *mname;
                        char **params = NULL;
                        int nparams = 0, cap = 0;
                        int variadic = 0;
                        char *pp;
                        char *endp;
                        if (rp == NULL || rp < lp)
                            error("bad function-like macro: %s", sig);
                        mname = xstrndup(sig, (size_t)(lp - sig));
                        pp = lp + 1;
                        endp = rp;
                        while (pp < endp) {
                            char *comma;
                            char *tok;
                            while (pp < endp && (*pp == ' ' || *pp == '\t'))
                                pp++;
                            comma = pp;
                            while (comma < endp && *comma != ',')
                                comma++;
                            tok = pp_trim_dup(pp, (size_t)(comma - pp));
                            if (strcmp(tok, "...") == 0)
                                variadic = 1;
                            else if (*tok != '\0')
                                pp_add_arg(&params, &nparams, &cap, tok);
                            else
                                free(tok);
                            pp = (comma < endp) ? comma + 1 : endp;
                        }
                        macro_define_func(mname, params, nparams, variadic, body);
                        while (nparams > 0)
                            free(params[--nparams]);
                        free(params);
                        free(mname);
                    } else {
                        macro_define(sig, body);
                    }
                }
            } else if (strcmp(d, "undef") == 0) {
                if (active)
                    macro_undef(arg);
            } else if (strcmp(d, "ifdef") == 0 || strcmp(d, "ifndef") == 0) {
                int defined = macro_find(arg) != NULL;
                if (d[2] == 'n')
                    defined = !defined;
                if (cond_top >= 64) error("#if nesting too deep");
                cond_stack[cond_top++] = active;
                active = active && defined;
            } else if (strcmp(d, "if") == 0) {
                int v = 0;
                if (starts_with(arg, "defined(")) {
                    char *end = strchr(arg + 8, ')');
                    char *nm = end ? xstrndup(arg + 8, (size_t)(end - arg - 8))
                                   : xstrdup(arg + 8);
                    v = macro_find(nm) != NULL;
                    free(nm);
                } else if (starts_with(arg, "defined ")) {
                    v = macro_find(arg + 8) != NULL;
                } else {
                    v = (arg[0] == '0') ? 0 : 1;
                }
                if (cond_top >= 64) error("#if nesting too deep");
                cond_stack[cond_top++] = active;
                active = active && v;
            } else if (strcmp(d, "else") == 0) {
                if (cond_top == 0)
                    error("#else without #if");
                active = cond_stack[cond_top - 1] && !active;
            } else if (strcmp(d, "endif") == 0) {
                if (cond_top == 0)
                    error("#endif without #if");
                active = cond_stack[--cond_top];
            } else if (strcmp(d, "include") == 0) {
                if (active) {
                    char *name;
                    int angled;
                    char *found;
                    char *sub;
                    if (arg[0] == '"') {
                        char *end = strchr(arg + 1, '"');
                        if (!end)
                            error("bad #include");
                        name = xstrndup(arg + 1, (size_t)(end - arg - 1));
                        angled = 0;
                    } else if (arg[0] == '<') {
                        char *end = strchr(arg + 1, '>');
                        if (!end)
                            error("bad #include");
                        name = xstrndup(arg + 1, (size_t)(end - arg - 1));
                        angled = 1;
                    } else {
                        error("bad #include");
                    }
                    found = find_include(name, path, angled, inc);
                    if (found == NULL)
                        error("include not found: %s", name);
                    sub = read_file(found);
                    pp_file(found, sub, inc, out, depth + 1);
                    free(sub);
                    free(found);
                    free(name);
                    {
                        char lmark[4096];
                        int n = snprintf(lmark, sizeof(lmark),
                                         "#line %d \"%s\"\n", cur_line + 1, path);
                        if (n > 0)
                            buf_put(out, lmark, (size_t)n < sizeof(lmark) ? (size_t)n : sizeof(lmark) - 1);
                    }
                    expected = cur_line + 1;
                }
            } else if (strcmp(d, "error") == 0) {
                if (active)
                    error("#error %s", arg);
            } else if (strcmp(d, "pragma") == 0 || strcmp(d, "line") == 0) {
                /* ignore */
            } else if (strcmp(d, "") == 0) {
                /* null directive */
            } else if (!active) {
                /* 跳过组（#if 0）中的未知指令按 GCC 行为忽略；
                 * 典型场景：注释块里以 # 开头的日志文本。 */
            } else {
                error("unknown preprocessor directive: #%s", d);
            }
            free(linebuf);
            continue;
        }

        if (active) {
            char *logical;
            pp_strip_comments(linebuf, &block_comment);
            logical = xstrdup(linebuf);
            while (pp_paren_balance(logical) > 0 && *p) {
                const char *peek = p;
                const char *l2 = p;
                const char *e2;
                char *next;
                size_t nlen;
                while (*peek == ' ' || *peek == '\t')
                    peek++;
                if (*peek == '#')
                    break;
                while (*p && *p != '\n')
                    p++;
                e2 = p;
                if (*p == '\n')
                    p++;
                next = xstrndup(l2, (size_t)(e2 - l2));
                pp_strip_comments(next, &block_comment);
                lineno++;
                nlen = strlen(logical) + strlen(next) + 2;
                logical = xrealloc(logical, nlen);
                strcat(logical, " ");
                strcat(logical, next);
                free(next);
            }
            {
                char *sub;
                char *ex;
                if (expected != cur_line) {
                    char lmark[4096];
                    int n = snprintf(lmark, sizeof(lmark),
                                     "#line %d \"%s\"\n", cur_line, path);
                    if (n > 0)
                        buf_put(out, lmark, (size_t)n < sizeof(lmark) ? (size_t)n : sizeof(lmark) - 1);
                }
                sub = subst_builtins(logical, cur_line, path);
                ex = expand_line(sub, 0);
                buf_puts(out, ex);
                buf_puts(out, "\n");
                free(ex);
                free(sub);
                expected = lineno;
            }
            free(logical);
        }
        free(linebuf);
    }
    if (cond_top != 0)
        error("unterminated #if");
    }
}

/* ---------------- AST ----------------
 * Node 表示语句/表达式；kind 决定字段复用（lhs/rhs/cond/then/els/body/args/var）。
 * Var 表示局部/全局变量；Init 表示初始化器（标量/字符串/列表）。
 * AST 由解析器构建，代码生成阶段只读。
 */

typedef struct Var Var;
typedef struct Node Node;

typedef struct Init Init;

struct Var {
    char *name;
    Type *ty;
    int is_local;
    int offset;
    int is_static;
    int is_extern;
    int is_defined;
    int init_zero;
    int64_t init_val;
    char *init_str;
    size_t init_len;
    /* 全局指针初始化为字符串字面量：gen_globals 生成 .quad .L.str.N */
    int has_init_str;
    int init_str_id;
    Init *init;
    int scope;
    Var *next;
};

struct Init {
    int kind; /* 0=scalar, 1=symbol, 2=string, 3=list */
    int64_t val;
    char *sym;
    char *str;
    Init **kids;
    int n;
};

typedef enum {
    ND_NUM, ND_STR, ND_VAR, ND_BIN, ND_UNARY, ND_ASSIGN, ND_OPASSIGN,
    ND_PREINC, ND_PREDEC, ND_POSTINC, ND_POSTDEC,
    ND_CALL, ND_IF, ND_WHILE, ND_FOR, ND_DO, ND_RETURN, ND_BLOCK,
    ND_EXPR_STMT, ND_DECL, ND_ADDR, ND_DEREF, ND_INDEX, ND_CAST,
    ND_SIZEOF, ND_COND, ND_COMMA, ND_BREAK, ND_CONTINUE, ND_MEMBER,
    ND_VA_ARG
} NodeKind;

struct Node {
    NodeKind kind;
    Type *ty;
    Node *lhs, *rhs, *cond, *then, *els, *init, *inc, *body, *next, *args;
    int64_t val;
    char *name;
    Var *var;
    Member *member;
    int is_arrow;
    int op;
    int line;               /* 语句/表达式起始源码行（用于 DWARF line 表） */
};

static Token *g_tok;

static Node *new_node(NodeKind k)
{
    Node *n = xmalloc(sizeof(*n));
    memset(n, 0, sizeof(*n));
    n->kind = k;
    n->line = g_tok ? g_tok->line : g_src_line;
    return n;
}

static Node *new_num(int64_t v)
{
    Node *n = new_node(ND_NUM);
    n->val = v;
    n->ty = ty_int;
    return n;
}

/* ---------------- 解析器 ----------------
 * 递归下降：declspec_type/declarator 处理声明，primary/postfix/unary/...
 * 按 C 优先级分层处理表达式；stmt/compound_stmt 处理语句；
 * parse_program 负责顶层声明、函数定义与 .init_array 属性收集。
 * 符号作用域用 g_scope + Var 链表实现；typedef 单独建表。
 */

static void report_token(void)
{
    Token *t = g_tok;
    int n = 0;
    if (t != NULL)
        fprintf(stderr, " (line %d)", t->line);
    while (t != NULL && n < 8) {
        fprintf(stderr, " [%s]", t->str ? t->str : "?");
        t = t->next;
        n++;
    }
}
static Var *g_locals;
static Var *g_all_locals;
static Var *g_globals;
static int g_scope;
static int g_local_off;
static Type *g_cur_ret;
static int g_str_id;

typedef struct Typedef Typedef;
struct Typedef {
    char *name;
    Type *ty;
    Typedef *next;
};
static Typedef *g_typedefs;

typedef struct Function Function;
struct Function {
    char *name;
    Type *ty;
    Var **param_vars;
    Node *body;
    int stack_size;
    int is_static;
    Var *va_area;
    int dbg_end_label;
    Var **vars;
    int nvars;
    Function *next;
};
static Function *g_funcs;
static Function *g_cur_fn;
static char *g_parse_func_name;

typedef struct AttrFn AttrFn;
struct AttrFn {
    char *name;
    int kind; /* 0=constructor, 1=destructor */
    AttrFn *next;
};
static AttrFn *g_attr_fns;

static Var **g_fn_vars;
static int g_fn_nvars;
static int g_fn_capvars;

static void add_attr_fn(const char *name, int kind)
{
    AttrFn *a;
    for (a = g_attr_fns; a != NULL; a = a->next) {
        if (a->kind == kind && strcmp(a->name, name) == 0)
            return;
    }
    a = xmalloc(sizeof(*a));
    a->name = xstrdup(name);
    a->kind = kind;
    a->next = g_attr_fns;
    g_attr_fns = a;
}

typedef struct {
    Type *ty;
    int is_typedef;
    int is_static;
    int is_extern;
} DeclSpec;

static void enter_scope(void) { g_scope++; }

static void leave_scope(void)
{
    while (g_locals && g_locals->scope == g_scope) {
        Var *v = g_locals;
        g_locals = v->next;
        /* 保留对象存活：AST/代码生成仍持有该指针 */
        v->next = g_all_locals;
        g_all_locals = v;
    }
    g_scope--;
}

static int is(int k) { return g_tok->kind == k; }

static int consume(int k)
{
    if (is(k)) {
        g_tok = g_tok->next;
        return 1;
    }
    return 0;
}

static void expect(int k)
{
    if (!consume(k))
        error("unexpected token (kind %d)", k);
}

static Var *find_var(const char *name)
{
    Var *v;
    for (v = g_locals; v; v = v->next) {
        if (strcmp(v->name, name) == 0)
            return v;
    }
    for (v = g_globals; v; v = v->next) {
        if (strcmp(v->name, name) == 0)
            return v;
    }
    return NULL;
}

static Type *find_typedef(const char *name)
{
    Typedef *t;
    for (t = g_typedefs; t; t = t->next) {
        if (strcmp(t->name, name) == 0)
            return t->ty;
    }
    return NULL;
}

static Var *new_local(const char *name, Type *ty)
{
    Var *v;
    if ((ty->kind == TY_STRUCT || ty->kind == TY_UNION) && !ty->is_complete)
        error("incomplete type: %s", name);
    v = xmalloc(sizeof(*v));
    memset(v, 0, sizeof(*v));
    v->name = xstrdup(name);
    v->ty = ty;
    v->is_local = 1;
    v->scope = g_scope;
    g_local_off += (int)ty->size;
    g_local_off = (g_local_off + 7) & ~7;
    v->offset = g_local_off;
    v->next = g_locals;
    g_locals = v;
    if (g_fn_nvars == g_fn_capvars) {
        g_fn_capvars = g_fn_capvars ? g_fn_capvars * 2 : 32;
        g_fn_vars = xrealloc(g_fn_vars, sizeof(Var *) * (size_t)g_fn_capvars);
    }
    g_fn_vars[g_fn_nvars++] = v;
    return v;
}

static Var *new_global(const char *name, Type *ty)
{
    Var *v;
    if ((ty->kind == TY_STRUCT || ty->kind == TY_UNION) && !ty->is_complete)
        error("incomplete type: %s", name);
    v = xmalloc(sizeof(*v));
    memset(v, 0, sizeof(*v));
    v->name = xstrdup(name);
    v->ty = ty;
    v->next = g_globals;
    g_globals = v;
    return v;
}

static Node *expr(void);
static Node *assign(void);
static Node *conditional(void);
static Node *cast_expr(void);
static Node *unary(void);
static Node *stmt(void);
static Node *compound_stmt(void);
static Type *declspec_type(DeclSpec *ds);
static Type *declarator(Type *base, char **name);
static Type *typename(void);
static Type *struct_decl(int is_union);
static Type *enum_decl(void);
static int intern_string(const char *s);
static Init *parse_initializer(Type *ty);

static int64_t eval_const(Node *n, int *ok)
{
    int64_t a, b;
    int oka = 1, okb = 1;
    *ok = 1;
    switch (n->kind) {
    case ND_NUM:
        return n->val;
    case ND_SIZEOF:
        return n->val;
    case ND_CAST: {
        int64_t v = eval_const(n->lhs, ok);
        if (!*ok)
            return 0;
        if (n->ty->kind == TY_BOOL)
            return v != 0;
        if (n->ty->size < 8) {
            int bits = (int)n->ty->size * 8;
            uint64_t mask = (1ULL << bits) - 1;
            uint64_t u = (uint64_t)v & mask;
            if (!n->ty->is_unsigned && (u & (1ULL << (bits - 1))))
                return (int64_t)(u | ~mask);
            return (int64_t)u;
        }
        return v;
    }
    case ND_UNARY:
        a = eval_const(n->lhs, &oka);
        if (!oka) { *ok = 0; return 0; }
        switch (n->op) {
        case '+': return a;
        /* 常量求值使用 64 位二补码回绕，避免宿主 signed overflow UB */
        case '-': return (int64_t)(0u - (uint64_t)a);
        case '!': return !a;
        case '~': return ~a;
        default: *ok = 0; return 0;
        }
    case ND_BIN:
        a = eval_const(n->lhs, &oka);
        b = eval_const(n->rhs, &okb);
        if (!oka || !okb) { *ok = 0; return 0; }
        switch (n->op) {
        case '+': return (int64_t)((uint64_t)a + (uint64_t)b);
        case '-': return (int64_t)((uint64_t)a - (uint64_t)b);
        case '*': return (int64_t)((uint64_t)a * (uint64_t)b);
        case '/':
            if (b == 0) { *ok = 0; return 0; }
            if (a == INT64_MIN && b == -1) return INT64_MIN;  /* 回绕 */
            return a / b;
        case '%':
            if (b == 0) { *ok = 0; return 0; }
            if (a == INT64_MIN && b == -1) return 0;
            return a % b;
        case TK_SHL:
            if (b < 0 || b >= 64) { *ok = 0; return 0; }
            return (int64_t)((uint64_t)a << (unsigned)b);
        case TK_SHR:
            if (b < 0 || b >= 64) { *ok = 0; return 0; }
            /* 显式算术右移，避免依赖宿主对有符号右移的实现定义行为 */
            if (a >= 0)
                return (int64_t)((uint64_t)a >> (unsigned)b);
            return (int64_t)~(~(uint64_t)a >> (unsigned)b);
        case '&': return a & b;
        case '|': return a | b;
        case '^': return a ^ b;
        case TK_EQ: return a == b;
        case TK_NE: return a != b;
        case '<': return a < b;
        case TK_LE: return a <= b;
        case '>': return a > b;
        case TK_GE: return a >= b;
        case TK_ANDAND: return a && b;
        case TK_OROR: return a || b;
        default: *ok = 0; return 0;
        }
    case ND_COND:
        a = eval_const(n->cond, &oka);
        if (!oka) { *ok = 0; return 0; }
        return eval_const(a ? n->then : n->els, ok);
    case ND_COMMA: {
        int okl = 1;
        (void)eval_const(n->lhs, &okl);
        if (!okl) {
            /* 左操作数有副作用（调用/赋值/自增等）时不能整体折叠 */
            *ok = 0;
            return 0;
        }
        return eval_const(n->rhs, ok);
    }
    default:
        *ok = 0;
        return 0;
    }
}

static void skip_qualifiers(void)
{
    while (is(TK_CONST) || is(TK_VOLATILE) || is(TK_RESTRICT))
        g_tok = g_tok->next;
}

static Type *declspec_type(DeclSpec *ds)
{
    int uns = 0, sign = 0, longs = 0, shorts = 0;
    Type *ty = NULL;
    memset(ds, 0, sizeof(*ds));
    for (;;) {
        if (consume(TK_TYPEDEF)) { ds->is_typedef = 1; continue; }
        if (consume(TK_STATIC)) { ds->is_static = 1; continue; }
        if (consume(TK_EXTERN)) { ds->is_extern = 1; continue; }
        if (consume(TK_AUTO) || consume(TK_REGISTER) || consume(TK_INLINE) ||
            consume(TK_CONST) || consume(TK_VOLATILE) || consume(TK_RESTRICT))
            continue;
        break;
    }
    {
        int has_int = 0, has_char = 0, has_void = 0, has_bool = 0;
        for (;;) {
            if (consume(TK_CONST) || consume(TK_VOLATILE) ||
                consume(TK_RESTRICT))
                continue;
            if (consume(TK_UNSIGNED)) { uns = 1; continue; }
            if (consume(TK_SIGNED)) { sign = 1; continue; }
            if (consume(TK_LONG)) { longs++; continue; }
            if (consume(TK_SHORT)) { shorts = 1; continue; }
            if (consume(TK_INT)) { has_int = 1; continue; }
            if (consume(TK_CHAR)) { has_char = 1; continue; }
            if (consume(TK_VOID)) { has_void = 1; continue; }
            if (consume(TK_BOOL)) { has_bool = 1; continue; }
            break;
        }
        if (is(TK_STRUCT) || is(TK_UNION)) {
            int is_union = is(TK_UNION);
            g_tok = g_tok->next;
            ty = struct_decl(is_union);
        } else if (is(TK_ENUM)) {
            g_tok = g_tok->next;
            ty = enum_decl();
        } else if (has_void)
            ty = ty_void;
        else if (has_bool)
            ty = ty_bool;
        else if (has_char)
            ty = uns ? ty_uchar : (sign ? ty_schar : ty_char);
        else if (shorts)
            ty = uns ? ty_ushort : ty_short;
        else if (longs)
            ty = uns ? ty_ulong : ty_long;
        else if (has_int || uns || sign)
            ty = uns ? ty_uint : ty_int;
        else if (is(TK_IDENT)) {
            Type *td = find_typedef(g_tok->str);
            if (td != NULL) {
                ty = td;
                g_tok = g_tok->next;
            }
        }
        if (ty == NULL)
            error("type expected");
    }
    skip_qualifiers();
    ds->ty = ty;
    return ty;
}

static Type *typename(void)
{
    DeclSpec ds;
    Type *base = declspec_type(&ds);
    char *name = NULL;
    return declarator(base, &name);
}

static Type *func_params(Type *ret)
{
    Type **pt = NULL;
    char **pn = NULL;
    int n = 0, cap = 0, variadic_flag = 0;

    expect('(');
    if (is(TK_VOID) && g_tok->next->kind == ')') {
        g_tok = g_tok->next;
    } else if (!is(')')) {
        for (;;) {
            DeclSpec ds;
            Type *pb = declspec_type(&ds);
            char *pname = NULL;
            Type *ptype;
            if (consume(TK_ELLIPSIS)) {
                variadic_flag = 1;
                break;
            }
            ptype = declarator(pb, &pname);
            if (ptype->kind == TY_ARRAY)
                ptype = ptr_to(ptype->base);
            else if (ptype->kind == TY_FUNC)
                ptype = ptr_to(ptype);
            if (n == cap) {
                cap = cap ? cap * 2 : 8;
                pt = xrealloc(pt, sizeof(*pt) * (size_t)cap);
                pn = xrealloc(pn, sizeof(*pn) * (size_t)cap);
            }
            pt[n] = ptype;
            pn[n] = pname;
            n++;
            if (!consume(','))
                break;
            if (is(TK_ELLIPSIS)) {
                variadic_flag = 1;
                g_tok = g_tok->next;
                break;
            }
        }
    }
    expect(')');
    return func_type(ret, pt, pn, n, variadic_flag);
}

static Type *declarator(Type *base, char **name)
{
    if (is('(') && g_tok->next != NULL && g_tok->next->kind == '*') {
        int stars = 0;
        g_tok = g_tok->next; /* '(' */
        while (consume('*')) {
            stars++;
            skip_qualifiers();
        }
        if (is(TK_IDENT)) {
            *name = g_tok->str;
            g_tok = g_tok->next;
        }
        expect(')');
        if (!is('('))
            error("function pointer parameters expected");
        base = func_params(base);
        while (stars-- > 0)
            base = ptr_to(base);
        return base;
    }
    while (consume('*')) {
        skip_qualifiers();
        base = ptr_to(base);
    }
    if (is(TK_IDENT)) {
        *name = g_tok->str;
        g_tok = g_tok->next;
    } else {
        *name = NULL;
    }
    if (consume('[')) {
        int64_t len = 0;
        if (!is(']')) {
            Node *e = conditional();
            int ok = 0;
            len = eval_const(e, &ok);
            if (!ok)
                error("array size must be constant");
        }
        expect(']');
        if (len < 0)
            error("negative array size");
        base = array_of(base, (size_t)len);
    }
    if (is('('))
        base = func_params(base);
    return base;
}

static Type *struct_decl(int is_union)
{
    char *tag = NULL;
    Type *ty;

    if (is(TK_IDENT)) {
        tag = g_tok->str;
        g_tok = g_tok->next;
    }
    if (consume('{')) {
        if (tag != NULL) {
            ty = new_tag(tag, is_union);
            if (ty->is_complete) {
                /* 不同作用域中的同名 tag 重定义：换一个新类型并更新映射 */
                Type *nt = new_type(is_union ? TY_UNION : TY_STRUCT, 0, 1, 0);
                Type **pp = &g_tags;
                nt->is_union = is_union;
                nt->tag_name = xstrdup(tag);
                while (*pp != NULL && *pp != ty)
                    pp = &(*pp)->tag_next;
                if (*pp == ty)
                    *pp = ty->tag_next;
                nt->tag_next = g_tags;
                g_tags = nt;
                ty = nt;
            }
        } else {
            ty = new_type(is_union ? TY_UNION : TY_STRUCT, 0, 1, 0);
            ty->is_union = is_union;
        }
        if (ty->is_complete)
            error("redefinition of struct/union");
        while (!consume('}')) {
            DeclSpec ds;
            Type *base = declspec_type(&ds);
            for (;;) {
                char *name = NULL;
                Type *mty;
                if (is(';'))
                    break;
                mty = declarator(base, &name);
                if (name == NULL)
                    error("member name expected");
                if (is(':'))
                    error("bit-fields are not supported");
                if (mty->kind == TY_FUNC)
                    error("function members are not supported");
                member_add(ty, name, mty);
                if (!consume(','))
                    break;
            }
            expect(';');
        }
        ty->size = align_up_size(ty->size, ty->align);
        ty->is_complete = 1;
        return ty;
    }
    if (tag == NULL)
        error("struct/union tag expected");
    return new_tag(tag, is_union);
}

static Type *enum_decl(void)
{
    if (is(TK_IDENT))
        g_tok = g_tok->next;
    if (consume('{')) {
        int64_t val = 0;
        while (!consume('}')) {
            char *name;
            if (!is(TK_IDENT))
                error("enum constant expected");
            name = g_tok->str;
            g_tok = g_tok->next;
            if (consume('=')) {
                Node *e = conditional();
                int ok = 0;
                val = eval_const(e, &ok);
                if (!ok)
                    error("enum value must be constant");
            }
            add_enum_const(name, val);
            val++;
            if (!consume(','))
                break;
        }
        expect('}');
    }
    return ty_int;
}

static Node *new_binary(int op, Node *lhs, Node *rhs)
{
    Node *n = new_node(ND_BIN);
    n->op = op;
    n->lhs = lhs;
    n->rhs = rhs;
    if (op == TK_EQ || op == TK_NE || op == '<' || op == TK_LE ||
        op == '>' || op == TK_GE || op == TK_ANDAND || op == TK_OROR)
        n->ty = ty_int;
    else if (is_ptr(lhs->ty) && is_ptr(rhs->ty) && op == '-')
        n->ty = ty_long;
    else if (is_ptr(lhs->ty) && (op == '+' || op == '-'))
        n->ty = ptr_to(base_type(lhs->ty));
    else if (is_ptr(rhs->ty) && op == '+')
        n->ty = ptr_to(base_type(rhs->ty));
    else if (is_integer(lhs->ty) && is_integer(rhs->ty)) {
        Type *r = (lhs->ty->size >= rhs->ty->size) ? lhs->ty : rhs->ty;
        if (r->size < 4)
            r = ty_int;
        if (lhs->ty->is_unsigned || rhs->ty->is_unsigned)
            r = (r->size == 4) ? ty_uint : ty_ulong;
        n->ty = r;
    } else {
        n->ty = ty_long;
    }
    return n;
}

static Node *primary(void)
{
    if (consume('(')) {
        Node *n = expr();
        expect(')');
        return n;
    }
    if (is(TK_NUM)) {
        Node *n = new_num(g_tok->val);
        g_tok = g_tok->next;
        return n;
    }
    if (is(TK_STR)) {
        Node *n = new_node(ND_STR);
        n->name = g_tok->str;
        n->val = g_str_id++;
        n->ty = ptr_to(ty_char);
        g_tok = g_tok->next;
        return n;
    }
    if (is(TK_IDENT)) {
        char *name = g_tok->str;
        if (strcmp(name, "__func__") == 0) {
            Node *n = new_node(ND_STR);
            n->name = xstrdup(g_parse_func_name ? g_parse_func_name : "");
            n->val = g_str_id++;
            n->ty = ptr_to(ty_char);
            g_tok = g_tok->next;
            return n;
        }
        {
        Var *v = find_var(name);
        g_tok = g_tok->next;
        if (v == NULL) {
            int ok = 0;
            int64_t ev = find_enum_const(name, &ok);
            if (ok)
                return new_num(ev);
            if (is('(')) {
                Node *n = new_node(ND_VAR);
                n->name = name;
                n->var = NULL;
                n->ty = func_type(ty_int, NULL, NULL, 0, 0);
                return n;
            }
            error("undefined variable: %s", name);
        }
        {
            Node *n = new_node(ND_VAR);
            n->name = name;
            n->var = v;
            n->ty = v->ty;
            return n;
        }
        }
    }
    error("unexpected token in expression");
    return NULL;
}

static Node *postfix(void)
{
    Node *n = primary();
    for (;;) {
        if (consume('[')) {
            Node *idx = expr();
            expect(']');
            Node *p = new_binary('+', n, idx);
            Node *d = new_node(ND_DEREF);
            d->lhs = p;
            d->ty = base_type(n->ty);
            n = d;
            continue;
        }
        if (consume('(')) {
            Node *call = new_node(ND_CALL);
            Node *head = NULL, **tail = &head;
            if (n->kind == ND_VAR && n->var == NULL && n->name != NULL &&
                strcmp(n->name, "__builtin_va_arg") == 0) {
                Node *ap = assign();
                Type *ty;
                Node *va;
                expect(',');
                ty = typename();
                expect(')');
                va = new_node(ND_VA_ARG);
                va->lhs = ap;
                va->ty = ty;
                n = va;
                continue;
            }
            if (!is(')')) {
                for (;;) {
                    Node *a = assign();
                    *tail = a;
                    tail = &a->next;
                    if (!consume(','))
                        break;
                }
            }
            expect(')');
            {
                Type *ft = NULL;
                if (n->kind == ND_VAR) {
                    if (n->var == NULL) {
                        call->name = n->name;
                        call->lhs = NULL;
                    } else if (n->var->ty->kind == TY_FUNC) {
                        ft = n->var->ty;
                        call->name = n->var->name;
                        call->lhs = NULL;
                    } else if (n->var->ty->kind == TY_PTR &&
                               n->var->ty->base->kind == TY_FUNC) {
                        ft = n->var->ty->base;
                        call->lhs = n;
                        call->name = NULL;
                    } else {
                        error("not a function: %s", n->var->name);
                    }
                } else if (n->ty != NULL && n->ty->kind == TY_PTR &&
                           n->ty->base->kind == TY_FUNC) {
                    ft = n->ty->base;
                    call->lhs = n;
                    call->name = NULL;
                } else {
                    error("indirect call needs a function pointer");
                }
                call->args = head;
                call->ty = (ft != NULL) ? ft->ret : ty_int;
            }
            n = call;
            continue;
        }
        if (consume('.')) {
            char *mname;
            Member *m;
            Node *mn;
            if (!is(TK_IDENT))
                error("member name expected");
            mname = g_tok->str;
            g_tok = g_tok->next;
            if (n->ty == NULL ||
                (n->ty->kind != TY_STRUCT && n->ty->kind != TY_UNION))
                error("member access on non-struct");
            if (!n->ty->is_complete)
                error("member access on incomplete type");
            m = find_member(n->ty, mname);
            if (m == NULL)
                error("no such member: %s", mname);
            mn = new_node(ND_MEMBER);
            mn->lhs = n;
            mn->member = m;
            mn->ty = m->ty;
            mn->is_arrow = 0;
            n = mn;
            continue;
        }
        if (consume(TK_ARROW)) {
            char *mname;
            Member *m;
            Node *mn;
            Type *st;
            if (!is(TK_IDENT))
                error("member name expected");
            mname = g_tok->str;
            g_tok = g_tok->next;
            if (n->ty == NULL || n->ty->kind != TY_PTR)
                error("-> on non-pointer");
            st = n->ty->base;
            if (st == NULL || (st->kind != TY_STRUCT && st->kind != TY_UNION))
                error("-> on non-struct pointer");
            if (!st->is_complete)
                error("member access on incomplete type");
            m = find_member(st, mname);
            if (m == NULL)
                error("no such member: %s", mname);
            mn = new_node(ND_MEMBER);
            mn->lhs = n;
            mn->member = m;
            mn->ty = m->ty;
            mn->is_arrow = 1;
            n = mn;
            continue;
        }
        if (consume(TK_INC)) {
            Node *p = new_node(ND_POSTINC);
            p->lhs = n;
            p->ty = n->ty;
            n = p;
            continue;
        }
        if (consume(TK_DEC)) {
            Node *p = new_node(ND_POSTDEC);
            p->lhs = n;
            p->ty = n->ty;
            n = p;
            continue;
        }
        break;
    }
    return n;
}

static Node *unary(void)
{
    if (consume('+')) return cast_expr();
    if (consume('-')) {
        Node *n = new_node(ND_UNARY);
        n->op = '-';
        n->lhs = cast_expr();
        n->ty = n->lhs->ty;
        return n;
    }
    if (consume('!')) {
        Node *n = new_node(ND_UNARY);
        n->op = '!';
        n->lhs = cast_expr();
        n->ty = ty_int;
        return n;
    }
    if (consume('~')) {
        Node *n = new_node(ND_UNARY);
        n->op = '~';
        n->lhs = cast_expr();
        n->ty = n->lhs->ty;
        return n;
    }
    if (consume('&')) {
        Node *n = new_node(ND_ADDR);
        n->lhs = cast_expr();
        n->ty = ptr_to(n->lhs->ty);
        return n;
    }
    if (consume('*')) {
        Node *n = new_node(ND_DEREF);
        n->lhs = cast_expr();
        n->ty = base_type(n->lhs->ty);
        return n;
    }
    if (consume(TK_INC)) {
        Node *n = new_node(ND_PREINC);
        n->lhs = unary();
        n->ty = n->lhs->ty;
        return n;
    }
    if (consume(TK_DEC)) {
        Node *n = new_node(ND_PREDEC);
        n->lhs = unary();
        n->ty = n->lhs->ty;
        return n;
    }
    if (consume(TK_SIZEOF)) {
        Node *n = new_node(ND_SIZEOF);
        if (is('(') && (g_tok->next->kind == TK_INT || g_tok->next->kind == TK_CHAR ||
                        g_tok->next->kind == TK_LONG || g_tok->next->kind == TK_SHORT ||
                        g_tok->next->kind == TK_VOID || g_tok->next->kind == TK_UNSIGNED ||
                        g_tok->next->kind == TK_SIGNED || g_tok->next->kind == TK_BOOL ||
                        g_tok->next->kind == TK_CONST ||
                        g_tok->next->kind == TK_VOLATILE ||
                        g_tok->next->kind == TK_STRUCT ||
                        g_tok->next->kind == TK_UNION ||
                        g_tok->next->kind == TK_ENUM ||
                        (g_tok->next->kind == TK_IDENT &&
                         find_typedef(g_tok->next->str) != NULL))) {
            Type *ty;
            /* 尝试按类型解析；失败则回退到表达式 */
            Token *save = g_tok;
            consume('(');
            ty = typename();
            if (!is(')')) {
                g_tok = save;
            } else {
                expect(')');
                if ((ty->kind == TY_STRUCT || ty->kind == TY_UNION) &&
                    !ty->is_complete)
                    error("sizeof incomplete type");
                n->val = (int64_t)ty->size;
                n->ty = ty_ulong;
                return n;
            }
        }
        n->lhs = unary();
        if ((n->lhs->ty->kind == TY_STRUCT || n->lhs->ty->kind == TY_UNION) &&
            !n->lhs->ty->is_complete)
            error("sizeof incomplete type");
        n->val = (int64_t)n->lhs->ty->size;
        n->ty = ty_ulong;
        return n;
    }
    return postfix();
}

static Node *cast_expr(void)
{
    if (is('(')) {
        Token *save = g_tok;
        Token *p = g_tok->next;
        if (p->kind == TK_INT || p->kind == TK_CHAR || p->kind == TK_LONG ||
            p->kind == TK_SHORT || p->kind == TK_VOID || p->kind == TK_UNSIGNED ||
            p->kind == TK_SIGNED || p->kind == TK_BOOL ||
            p->kind == TK_CONST || p->kind == TK_VOLATILE ||
            p->kind == TK_STRUCT || p->kind == TK_UNION || p->kind == TK_ENUM ||
            (p->kind == TK_IDENT && find_typedef(p->str) != NULL)) {
            Type *ty;
            Node *n;
            consume('(');
            ty = typename();
            expect(')');
            n = new_node(ND_CAST);
            n->lhs = cast_expr();
            n->ty = ty;
            return n;
        }
        g_tok = save;
    }
    return unary();
}

static Node *mul_expr(void)
{
    Node *n = cast_expr();
    for (;;) {
        if (consume('*')) n = new_binary('*', n, cast_expr());
        else if (consume('/')) n = new_binary('/', n, cast_expr());
        else if (consume('%')) n = new_binary('%', n, cast_expr());
        else return n;
    }
}

static Node *add_expr(void)
{
    Node *n = mul_expr();
    for (;;) {
        if (consume('+')) n = new_binary('+', n, mul_expr());
        else if (consume('-')) n = new_binary('-', n, mul_expr());
        else return n;
    }
}

static Node *shift_expr(void)
{
    Node *n = add_expr();
    for (;;) {
        if (consume(TK_SHL)) n = new_binary(TK_SHL, n, add_expr());
        else if (consume(TK_SHR)) n = new_binary(TK_SHR, n, add_expr());
        else return n;
    }
}

static Node *rel_expr(void)
{
    Node *n = shift_expr();
    for (;;) {
        if (consume('<')) n = new_binary('<', n, shift_expr());
        else if (consume(TK_LE)) n = new_binary(TK_LE, n, shift_expr());
        else if (consume('>')) n = new_binary('>', n, shift_expr());
        else if (consume(TK_GE)) n = new_binary(TK_GE, n, shift_expr());
        else return n;
    }
}

static Node *eq_expr(void)
{
    Node *n = rel_expr();
    for (;;) {
        if (consume(TK_EQ)) n = new_binary(TK_EQ, n, rel_expr());
        else if (consume(TK_NE)) n = new_binary(TK_NE, n, rel_expr());
        else return n;
    }
}

static Node *bitand_expr(void)
{
    Node *n = eq_expr();
    while (consume('&'))
        n = new_binary('&', n, eq_expr());
    return n;
}

static Node *bitxor_expr(void)
{
    Node *n = bitand_expr();
    while (consume('^'))
        n = new_binary('^', n, bitand_expr());
    return n;
}

static Node *bitor_expr(void)
{
    Node *n = bitxor_expr();
    while (consume('|'))
        n = new_binary('|', n, bitxor_expr());
    return n;
}

static Node *logand_expr(void)
{
    Node *n = bitor_expr();
    while (consume(TK_ANDAND))
        n = new_binary(TK_ANDAND, n, bitor_expr());
    return n;
}

static Node *logor_expr(void)
{
    Node *n = logand_expr();
    while (consume(TK_OROR))
        n = new_binary(TK_OROR, n, logand_expr());
    return n;
}

static Node *conditional(void)
{
    Node *n = logor_expr();
    if (consume('?')) {
        Node *c = new_node(ND_COND);
        c->cond = n;
        c->then = expr();
        expect(':');
        c->els = conditional();
        c->ty = c->then->ty;
        return c;
    }
    return n;
}

static Node *assign(void)
{
    Node *n = conditional();
    if (consume('=')) {
        Node *a = new_node(ND_ASSIGN);
        a->lhs = n;
        a->rhs = assign();
        a->ty = n->ty;
        return a;
    }
    {
        static const struct { int tok; int op; } ops[] = {
            {TK_ADDEQ, '+'}, {TK_SUBEQ, '-'}, {TK_MULEQ, '*'},
            {TK_DIVEQ, '/'}, {TK_MODEQ, '%'}, {TK_ANDEQ, '&'},
            {TK_OREQ, '|'}, {TK_XOREQ, '^'}, {TK_SHLEQ, TK_SHL},
            {TK_SHREQ, TK_SHR}
        };
        size_t i;
        for (i = 0; i < sizeof(ops) / sizeof(ops[0]); i++) {
            if (consume(ops[i].tok)) {
                Node *a = new_node(ND_OPASSIGN);
                a->op = ops[i].op;
                a->lhs = n;
                a->rhs = assign();
                a->ty = n->ty;
                return a;
            }
        }
    }
    return n;
}

static Node *expr(void)
{
    Node *n = assign();
    while (consume(',')) {
        Node *c = new_node(ND_COMMA);
        c->lhs = n;
        c->rhs = assign();
        c->ty = c->rhs->ty;
        n = c;
    }
    return n;
}

static Init *new_init(int kind)
{
    Init *n = xmalloc(sizeof(*n));
    memset(n, 0, sizeof(*n));
    n->kind = kind;
    return n;
}

static int member_count(Type *ty)
{
    Member *m;
    int n = 0;
    for (m = ty->members; m != NULL; m = m->next)
        n++;
    return n;
}

static Member *nth_member(Type *ty, int idx)
{
    Member *m;
    int i = member_count(ty) - 1;
    for (m = ty->members; m != NULL; m = m->next, i--) {
        if (i == idx)
            return m;
    }
    return NULL;
}

static void init_add(Init *list, Init *kid)
{
    list->kids = xrealloc(list->kids, sizeof(Init *) * (size_t)(list->n + 1));
    list->kids[list->n++] = kid;
}

static Init *parse_initializer(Type *ty)
{
    if (is('{')) {
        Init *n = new_init(3);
        int idx = 0;
        g_tok = g_tok->next;
        if (is('}')) {
            g_tok = g_tok->next;
            return n;
        }
        while (!is('}')) {
            Type *ct = ty;
            if (ty->kind == TY_ARRAY) {
                ct = ty->base;
            } else if (ty->kind == TY_STRUCT) {
                Member *m = nth_member(ty, idx);
                ct = m ? m->ty : ty_int;
            } else if (ty->kind == TY_UNION) {
                Member *m = nth_member(ty, 0);
                ct = m ? m->ty : ty_int;
            }
            init_add(n, parse_initializer(ct));
            idx++;
            if (!consume(','))
                break;
            if (is('}'))
                break;
        }
        expect('}');
        return n;
    }
    if (is(TK_STR)) {
        Init *s = new_init(2);
        s->str = xstrdup(g_tok->str);
        g_tok = g_tok->next;
        return s;
    }
    {
        Node *e = assign();
        int ok = 0;
        int64_t v;
        if (e->kind == ND_STR) {
            Init *s = new_init(2);
            s->str = xstrdup(e->name);
            return s;
        }
        if (e->kind == ND_VAR && e->var != NULL && e->var->ty != NULL &&
            e->var->ty->kind == TY_FUNC) {
            Init *s = new_init(1);
            s->sym = xstrdup(e->name);
            return s;
        }
        if (e->kind == ND_ADDR && e->lhs != NULL &&
            e->lhs->kind == ND_VAR && e->lhs->var != NULL &&
            e->lhs->var->ty != NULL && e->lhs->var->ty->kind == TY_FUNC) {
            Init *s = new_init(1);
            s->sym = xstrdup(e->lhs->name);
            return s;
        }
        v = eval_const(e, &ok);
        if (!ok) {
            if (e->kind == ND_VAR && e->var != NULL && e->var->ty != NULL &&
                e->var->ty->kind != TY_FUNC) {
                Init *s = new_init(1);
                s->sym = xstrdup(e->name);
                return s;
            }
            error("unsupported initializer");
        }
        {
            Init *s = new_init(0);
            s->val = v;
            return s;
        }
    }
}

static int try_zero_brace(void)
{
    Token *save;
    if (!is('{'))
        return 0;
    save = g_tok;
    g_tok = g_tok->next;
    if (is(TK_NUM) && g_tok->val == 0) {
        g_tok = g_tok->next;
        consume(',');
        if (is('}')) {
            g_tok = g_tok->next;
            return 1;
        }
    }
    g_tok = save;
    return 0;
}

static Node *declaration(void)
{
    DeclSpec ds;
    Node head;
    Node *tail = &head;
    memset(&head, 0, sizeof(head));
    declspec_type(&ds);
    while (!is(';')) {
        char *name = NULL;
        Type *ty = declarator(ds.ty, &name);
        if (ds.is_typedef) {
            Typedef *t = xmalloc(sizeof(*t));
            if (name == NULL)
                error("typedef needs a name");
            t->name = xstrdup(name);
            t->ty = ty;
            t->next = g_typedefs;
            g_typedefs = t;
        } else {
            Var *v;
            Node *n;
            char *init_str = NULL;
            if (name == NULL)
                error("variable name expected");
            if (ty->kind == TY_ARRAY && ty->array_len == 0 && is('=') &&
                g_tok->next->kind == TK_STR) {
                init_str = g_tok->next->str;
                ty = array_of(ty_char, strlen(init_str) + 1);
            }
            if (ds.is_extern) {
                v = new_global(name, ty);
                v->is_extern = 1;
            } else if (ds.is_static) {
                error("static local variables are not supported");
            } else {
                v = new_local(name, ty);
            }
            n = new_node(ND_DECL);
            n->var = v;
            if (consume('=')) {
                if (try_zero_brace()) {
                    n->val = 1;
                } else if (ty->kind == TY_ARRAY) {
                    if (!is(TK_STR) || base_type(ty)->kind != TY_CHAR)
                        error("array initializer must be a string");
                    if (strlen(g_tok->str) > ty->size)
                        error("initializer-string for char array is too long");
                    n->name = g_tok->str;
                    g_tok = g_tok->next;
                } else {
                    n->lhs = assign();
                }
            }
            tail->next = n;
            tail = n;
        }
        if (!consume(','))
            break;
    }
    expect(';');
    return head.next;
}

static int decl_start(void)
{
    return is(TK_INT) || is(TK_CHAR) || is(TK_LONG) || is(TK_SHORT) ||
           is(TK_VOID) || is(TK_UNSIGNED) || is(TK_SIGNED) || is(TK_BOOL) ||
           is(TK_STRUCT) || is(TK_UNION) || is(TK_ENUM) ||
           is(TK_STATIC) || is(TK_EXTERN) || is(TK_TYPEDEF) || is(TK_CONST) ||
           is(TK_VOLATILE) || is(TK_AUTO) || is(TK_REGISTER) ||
           (is(TK_IDENT) && find_typedef(g_tok->str) != NULL);
}

static Node *compound_stmt(void)
{
    Node head;
    Node *tail = &head;
    Node *blk = new_node(ND_BLOCK);
    memset(&head, 0, sizeof(head));
    expect('{');
    enter_scope();
    while (!consume('}')) {
        Node *n;
        if (decl_start()) {
            n = declaration();
        } else if (consume(';')) {
            n = new_node(ND_BLOCK);
        } else {
            n = stmt();
        }
        if (n != NULL) {
            tail->next = n;
            while (tail->next)
                tail = tail->next;
        }
    }
    leave_scope();
    blk->body = head.next;
    return blk;
}

static Node *stmt(void)
{
    if (is('{'))
        return compound_stmt();
    if (consume(TK_RETURN)) {
        Node *n = new_node(ND_RETURN);
        if (!is(';'))
            n->lhs = expr();
        expect(';');
        return n;
    }
    if (consume(TK_IF)) {
        Node *n = new_node(ND_IF);
        expect('(');
        n->cond = expr();
        expect(')');
        n->then = stmt();
        if (consume(TK_ELSE))
            n->els = stmt();
        return n;
    }
    if (consume(TK_WHILE)) {
        Node *n = new_node(ND_WHILE);
        expect('(');
        n->cond = expr();
        expect(')');
        n->body = stmt();
        return n;
    }
    if (consume(TK_FOR)) {
        Node *n = new_node(ND_FOR);
        int scoped = 0;
        expect('(');
        if (decl_start()) {
            Node *blk;
            enter_scope();
            blk = new_node(ND_BLOCK);
            blk->body = declaration();
            n->init = blk;
            scoped = 1;
        } else {
            if (!is(';'))
                n->init = expr();
            expect(';');
        }
        if (!is(';'))
            n->cond = expr();
        expect(';');
        if (!is(')'))
            n->inc = expr();
        expect(')');
        n->body = stmt();
        if (scoped)
            leave_scope();
        return n;
    }
    if (consume(TK_DO)) {
        Node *n = new_node(ND_DO);
        n->body = stmt();
        if (!consume(TK_WHILE))
            error("expected while after do");
        expect('(');
        n->cond = expr();
        expect(')');
        expect(';');
        return n;
    }
    if (consume(TK_BREAK)) {
        expect(';');
        return new_node(ND_BREAK);
    }
    if (consume(TK_CONTINUE)) {
        expect(';');
        return new_node(ND_CONTINUE);
    }
    if (consume(TK_SWITCH)) error("switch is not supported");
    if (consume(TK_GOTO)) error("goto is not supported");
    if (consume(';'))
        return new_node(ND_BLOCK);
    {
        Node *n = new_node(ND_EXPR_STMT);
        n->lhs = expr();
        expect(';');
        return n;
    }
}

static void function_definition(Type *ty, char *name, DeclSpec ds)
{
    Function *fn = xmalloc(sizeof(*fn));
    int i;
    memset(fn, 0, sizeof(*fn));
    fn->name = xstrdup(name);
    fn->ty = ty;
    fn->is_static = ds.is_static;

    g_locals = NULL;
    g_scope = 1;
    g_local_off = 0;
    g_fn_nvars = 0;
    g_cur_ret = ty->ret;
    if (g_cur_ret->kind == TY_STRUCT || g_cur_ret->kind == TY_UNION)
        error("struct/union return types are not supported");

    if (ty->nparams > 32)
        error("more than 32 parameters are not supported");
    fn->param_vars = xmalloc(sizeof(Var *) * (size_t)(ty->nparams ? ty->nparams : 1));
    for (i = 0; i < ty->nparams; i++) {
        Var *v;
        if (ty->params[i]->kind == TY_STRUCT || ty->params[i]->kind == TY_UNION)
            error("struct/union parameters are not supported");
        v = new_local(ty->param_names[i] ? ty->param_names[i] : "arg", ty->params[i]);
        v->scope = 1;
        fn->param_vars[i] = v;
    }
    if (ty->is_variadic) {
        /* 简化 ABI：把 a0-a7 全部溢出到 64 字节保存区，va_list 指向其中
         * 第一个可变参数槽（每个参数占 8 字节）。 */
        fn->va_area = new_local("__va_area", array_of(ty_char, 192));
    }
    g_parse_func_name = fn->name;
    fn->body = compound_stmt();
    g_parse_func_name = NULL;
    fn->stack_size = (g_local_off + 15) & ~15;
    fn->vars = g_fn_vars;
    fn->nvars = g_fn_nvars;
    g_fn_vars = NULL;
    g_fn_nvars = 0;
    g_fn_capvars = 0;

    fn->next = g_funcs;
    g_funcs = fn;
}

/* 解析整个翻译单元：
 *   - 顶层声明/函数定义；
 *   - 收集 __attribute__((constructor/destructor)) 到 g_attr_fns；
 *   - 维护全局变量、函数、typedef、enum/tag 表。 */
static void parse_program(void)
{
    while (!is(TK_EOF)) {
        DeclSpec ds;
        int attr_ctor = 0, attr_dtor = 0;
        Type *base;
        char *name = NULL;
        Type *ty;

        while (is(TK_IDENT) && g_tok->str != NULL &&
               (strcmp(g_tok->str, "__xarch_ctor_attr__") == 0 ||
                strcmp(g_tok->str, "__xarch_dtor_attr__") == 0)) {
            if (strcmp(g_tok->str, "__xarch_ctor_attr__") == 0)
                attr_ctor = 1;
            else
                attr_dtor = 1;
            g_tok = g_tok->next;
        }
        base = declspec_type(&ds);
        while (is(TK_IDENT) && g_tok->str != NULL &&
               (strcmp(g_tok->str, "__xarch_ctor_attr__") == 0 ||
                strcmp(g_tok->str, "__xarch_dtor_attr__") == 0)) {
            if (strcmp(g_tok->str, "__xarch_ctor_attr__") == 0)
                attr_ctor = 1;
            else
                attr_dtor = 1;
            g_tok = g_tok->next;
        }
        if (is(';')) {
            g_tok = g_tok->next;
            continue;
        }
        ty = declarator(base, &name);
        while (is(TK_IDENT) && g_tok->str != NULL &&
               (strcmp(g_tok->str, "__xarch_ctor_attr__") == 0 ||
                strcmp(g_tok->str, "__xarch_dtor_attr__") == 0)) {
            if (strcmp(g_tok->str, "__xarch_ctor_attr__") == 0)
                attr_ctor = 1;
            else
                attr_dtor = 1;
            g_tok = g_tok->next;
        }
        if (name != NULL) {
            if (attr_ctor)
                add_attr_fn(name, 0);
            if (attr_dtor)
                add_attr_fn(name, 1);
        }
        if (ty->kind == TY_FUNC && !ds.is_typedef && name != NULL &&
            find_var(name) == NULL) {
            Var *fv = new_global(name, ty);
            fv->is_extern = 1;
        }
        if (ty->kind == TY_FUNC && is('{')) {
            if (name == NULL)
                error("function name expected");
            function_definition(ty, name, ds);
            continue;
        }
        /* 回退到全局声明：重新解析当前声明 */
        {
            /* declarator 已消费，手工完成剩余部分 */
            if (ds.is_typedef) {
                Typedef *t;
                if (name == NULL)
                    error("typedef needs a name");
                t = xmalloc(sizeof(*t));
                t->name = xstrdup(name);
                t->ty = ty;
                t->next = g_typedefs;
                g_typedefs = t;
            } else if (ty->kind != TY_FUNC) {
                Var *v = new_global(name, ty);
                v->is_static = ds.is_static;
                v->is_extern = ds.is_extern;
                if (consume('=')) {
                    if (try_zero_brace()) {
                        v->init_zero = 1;
                    } else if (is('{')) {
                        Init *ini = parse_initializer(ty);
                        if (ty->kind == TY_ARRAY && ty->array_len == 0) {
                            ty = array_of(ty->base, (size_t)ini->n);
                            v->ty = ty;
                        }
                        v->init = ini;
                    } else if (ty->kind == TY_ARRAY && is(TK_STR)) {
                        v->init_str = g_tok->str;
                        g_tok = g_tok->next;
                        if (ty->array_len == 0)
                            v->ty = array_of(ty_char, strlen(v->init_str) + 1);
                    } else if (ty->kind == TY_PTR && is(TK_STR)) {
                        v->has_init_str = 1;
                        v->init_str_id = intern_string(g_tok->str);
                        g_tok = g_tok->next;
                    } else {
                        Node *e = assign();
                        int ok = 0;
                        v->init_val = eval_const(e, &ok);
                        if (!ok)
                            error("global initializer must be constant");
                    }
                    v->is_defined = 1;
                }
            }
        }
        while (consume(',')) {
            char *n2 = NULL;
            Type *t2 = declarator(base, &n2);
            if (t2->kind != TY_FUNC) {
                Var *v = new_global(n2, t2);
                v->is_static = ds.is_static;
                v->is_extern = ds.is_extern;
                if (consume('=')) {
                    if (try_zero_brace()) {
                        v->init_zero = 1;
                        v->is_defined = 1;
                    } else if (is('{')) {
                        Init *ini = parse_initializer(t2);
                        if (t2->kind == TY_ARRAY && t2->array_len == 0) {
                            t2 = array_of(t2->base, (size_t)ini->n);
                            v->ty = t2;
                        }
                        v->init = ini;
                        v->is_defined = 1;
                    } else if (t2->kind == TY_PTR && is(TK_STR)) {
                        v->has_init_str = 1;
                        v->init_str_id = intern_string(g_tok->str);
                        g_tok = g_tok->next;
                        v->is_defined = 1;
                    } else {
                        Node *e = assign();
                        int ok = 0;
                        v->init_val = eval_const(e, &ok);
                        if (!ok)
                            error("global initializer must be constant");
                        v->is_defined = 1;
                    }
                }
            }
        }
        expect(';');
    }
}

/* ---------------- 代码生成 ----------------
 * 目标：RV64I + M 汇编，栈式求值：
 *   - 表达式结果放 a0；中间值压栈（push/pop）；
 *   - 局部变量通过 s0（帧指针）负偏移访问；
 *   - 函数序言保存 ra/s0，按需分配栈帧；调用点保持 16 字节对齐；
 *   - 每条指令可带 fac(0x0012) 前缀（g_emit_factor）。
 * 代码生成器在 emit 时同时记录语句行号，供 DWARF 行表使用。
 */

static FILE *g_out;
static int g_depth;
static int g_label;
static int g_return_label;
static int g_break_label;
static int g_cont_label;

/* -g：每个语句前记录（标签, 行号），供 .debug_line 生成使用。 */
static void emit(const char *fmt, ...);

typedef struct DbgLine DbgLine;
struct DbgLine {
    int label;
    int line;
    DbgLine *next;
};
static DbgLine *g_dbg_line_head;
static DbgLine *g_dbg_line_tail;
static int g_dbg_lines_on;

static void dbg_lines_reset(void)
{
    DbgLine *p = g_dbg_line_head;
    while (p != NULL) {
        DbgLine *next = p->next;
        free(p);
        p = next;
    }
    g_dbg_line_head = NULL;
    g_dbg_line_tail = NULL;
}

static void dbg_mark_line(int line)
{
    DbgLine *e;
    if (!g_dbg_lines_on || line <= 0)
        return;
    e = xmalloc(sizeof(*e));
    e->label = g_label++;
    e->line = line;
    e->next = NULL;
    emit(".L.dbg.loc.%d:\n", e->label);
    if (g_dbg_line_tail != NULL)
        g_dbg_line_tail->next = e;
    else
        g_dbg_line_head = e;
    g_dbg_line_tail = e;
}

/* 生成汇编时给每条指令加 fac() 前缀；项目默认安全因子 W=0x0012。 */
static const char *g_emit_factor = "0x0012";

static void emit(const char *fmt, ...)
{
    char sbuf[512];
    va_list ap, ap2;
    int n;
    char *buf = sbuf;
    const char *p;

    va_start(ap, fmt);
    va_copy(ap2, ap);
    n = vsnprintf(sbuf, sizeof(sbuf), fmt, ap);
    va_end(ap);
    if (n < 0) {
        va_end(ap2);
        return;
    }
    if ((size_t)n >= sizeof(sbuf)) {
        buf = xmalloc((size_t)n + 1);
        vsnprintf(buf, (size_t)n + 1, fmt, ap2);
    }
    va_end(ap2);

    p = buf;
    while (*p) {
        const char *eol = strchr(p, '\n');
        size_t len = eol ? (size_t)(eol - p) : strlen(p);
        const char *q = p;
        int has_tab = 0;

        while (*q == '\t' || *q == ' ') {
            if (*q == '\t')
                has_tab = 1;
            q++;
        }
        if (has_tab && *q != '\0' && *q != '.' &&
            !(len > 0 && p[len - 1] == ':')) {
            fputs("\tfac(", g_out);
            fputs(g_emit_factor, g_out);
            fputs(") ", g_out);
            fwrite(q, 1, (size_t)(p + len - q), g_out);
        } else {
            fwrite(p, 1, len, g_out);
        }
        if (!eol)
            break;
        fputc('\n', g_out);
        p = eol + 1;
    }
    if (buf != sbuf)
        free(buf);
}

static void push(void)
{
    emit("\taddi sp, sp, -8\n\tsd a0, 0(sp)\n");
    g_depth++;
}

static void pop(const char *reg)
{
    emit("\tld %s, 0(sp)\n\taddi sp, sp, 8\n", reg);
    g_depth--;
}

static void gen_expr(Node *n);
static void gen_addr(Node *n);
static void gen_stmt(Node *n);
static void branch_if_zero(Node *cond, const char *kind, int label);
static void branch_if_nonzero(Node *cond, const char *kind, int label);

static void emit_local_addr(int off);
static void emit_store_local(int off, const char *reg);

static void load(Type *ty)
{    if (ty->kind == TY_ARRAY || ty->kind == TY_FUNC)
        return;
    switch (ty->size) {
    case 1:
        emit("\t%s a0, 0(a0)\n", ty->is_unsigned ? "lbu" : "lb");
        break;
    case 2:
        emit("\t%s a0, 0(a0)\n", ty->is_unsigned ? "lhu" : "lh");
        break;
    case 4:
        emit("\t%s a0, 0(a0)\n", ty->is_unsigned ? "lwu" : "lw");
        break;
    default:
        emit("\tld a0, 0(a0)\n");
        break;
    }
}

static void store(Type *ty)
{
    if (ty->kind == TY_BOOL)
        emit("\tsnez a0, a0\n");
    switch (ty->size) {
    case 1: emit("\tsb a0, 0(a1)\n"); break;
    case 2: emit("\tsh a0, 0(a1)\n"); break;
    case 4: emit("\tsw a0, 0(a1)\n"); break;
    default: emit("\tsd a0, 0(a1)\n"); break;
    }
}

static void gen_cast(Type *ty)
{
    if (ty->kind == TY_BOOL) {
        emit("\tsnez a0, a0\n");
        return;
    }
    if ((ty->kind == TY_CHAR || ty->kind == TY_SHORT || ty->kind == TY_INT) &&
        ty->size < 8) {
        int sh = 64 - (int)(ty->size * 8);
        emit("\tslli a0, a0, %d\n", sh);
        emit("\t%s a0, a0, %d\n", ty->is_unsigned ? "srli" : "srai", sh);
    }
}

static void gen_addr(Node *n)
{
    if (n->kind == ND_VAR) {
        Var *v = n->var;
        if (v == NULL) {
            emit("\tla a0, %s\n", n->name);
            return;
        }
        if (v->is_local) {
            emit_local_addr(v->offset);
        } else {
            emit("\tla a0, %s\n", v->name);
        }
        return;
    }
    if (n->kind == ND_DEREF) {
        gen_expr(n->lhs);
        return;
    }
    if (n->kind == ND_MEMBER) {
        if (n->is_arrow)
            gen_expr(n->lhs);
        else
            gen_addr(n->lhs);
        if (n->member->offset <= 2047) {
            emit("\taddi a0, a0, %llu\n", (unsigned long long)n->member->offset);
        } else {
            emit("\tli t0, %llu\n\tadd a0, a0, t0\n",
                 (unsigned long long)n->member->offset);
        }
        return;
    }
    error("not an lvalue");
}

static void gen_struct_copy(Node *n)
{
    int l = g_label++;
    gen_addr(n->lhs);
    push();
    gen_addr(n->rhs);
    emit("\tmv t0, a0\n");
    pop("a1");
    emit("\tli t1, 0\n\tli t2, %llu\n", (unsigned long long)n->ty->size);
    emit(".L.copy.%d:\n", l);
    emit("\tbge t1, t2, .L.copy.end.%d\n", l);
    emit("\tadd t3, t0, t1\n\tlbu t4, 0(t3)\n");
    emit("\tadd t5, a1, t1\n\tsb t4, 0(t5)\n");
    emit("\taddi t1, t1, 1\n\tj .L.copy.%d\n", l);
    emit(".L.copy.end.%d:\n", l);
    emit("\tmv a0, a1\n");
}

/* 指针算术缩放：size=1 不缩放，2 的幂用 slli，其余 li+mul。 */
static int ptr_elem_size(Type *t)
{
    if (t != NULL && (t->kind == TY_PTR || t->kind == TY_ARRAY) &&
        t->base != NULL && t->base->size > 1)
        return (int)t->base->size;
    return 1;
}

static void scale_reg(const char *reg, int size)
{
    int sh = 0;
    if (size <= 1)
        return;
    if ((size & (size - 1)) == 0) {
        while ((1 << sh) < size)
            sh++;
        emit("\tslli %s, %s, %d\n", reg, reg, sh);
    } else {
        emit("\tli t0, %d\n\tmul %s, %s, t0\n", size, reg, reg);
    }
}

/* reg = reg + v；超出 addi 12 位立即数范围时用 li+add。 */
static void add_const(const char *reg, long v)
{
    if (v >= -2048 && v <= 2047) {
        emit("\taddi %s, %s, %ld\n", reg, reg, v);
    } else {
        emit("\tli t0, %ld\n\tadd %s, %s, t0\n", v, reg, reg);
    }
}

/* a0 = s0 - off；超过 12 位立即数时用 li+sub。 */
static void emit_local_addr(int off)
{
    if (off <= 2047) {
        emit("\taddi a0, s0, -%d\n", off);
    } else {
        emit("\tli t0, %d\n\tsub a0, s0, t0\n", off);
    }
}

/* *(s0 - off) = reg；off 过大时借助临时寄存器。 */
static void emit_store_local(int off, const char *reg)
{
    if (off <= 2047) {
        emit("\tsd %s, -%d(s0)\n", reg, off);
    } else {
        const char *tmp = (strcmp(reg, "t0") == 0) ? "t2" : "t0";
        emit("\tli %s, %d\n\tsub %s, s0, %s\n\tsd %s, 0(%s)\n",
             tmp, off, tmp, tmp, reg, tmp);
    }
}

/* 分配栈帧；超过 12 位立即数时用 li+sub。 */
static void emit_frame_alloc(int size)
{
    if (size <= 2047) {
        emit("\taddi sp, sp, -%d\n", size);
    } else {
        emit("\tli t0, %d\n\tsub sp, sp, t0\n", size);
    }
}

static void gen_binop(Node *n)
{
    int uns;
    if (n->op == TK_ANDAND) {
        int l_end = g_label++;
        gen_expr(n->lhs);
        emit("\tbeqz a0, .L.and.%d\n", l_end);
        gen_expr(n->rhs);
        emit("\tsnez a0, a0\n");
        emit(".L.and.%d:\n", l_end);
        return;
    }
    if (n->op == TK_OROR) {
        int l_end = g_label++;
        gen_expr(n->lhs);
        emit("\tbnez a0, .L.or.%d\n", l_end);
        gen_expr(n->rhs);
        emit(".L.or.%d:\n", l_end);
        emit("\tsnez a0, a0\n");
        return;
    }

    gen_expr(n->lhs);
    push();
    gen_expr(n->rhs);
    pop("a1");
    uns = n->lhs->ty->is_unsigned || n->rhs->ty->is_unsigned;

    switch (n->op) {
    case '+':
        if (is_ptr(n->lhs->ty) && is_integer(n->rhs->ty)) {
            scale_reg("a0", ptr_elem_size(n->lhs->ty));
            emit("\tadd a0, a1, a0\n");
        } else if (is_ptr(n->rhs->ty) && is_integer(n->lhs->ty)) {
            scale_reg("a1", ptr_elem_size(n->rhs->ty));
            emit("\tadd a0, a1, a0\n");
        } else {
            emit("\tadd a0, a1, a0\n");
        }
        break;
    case '-':
        if (is_ptr(n->lhs->ty) && is_ptr(n->rhs->ty)) {
            int size = ptr_elem_size(n->lhs->ty);
            emit("\tsub a0, a1, a0\n");
            if (size > 1)
                emit("\tli t0, %d\n\tdiv a0, a0, t0\n", size);
        } else if (is_ptr(n->lhs->ty) && is_integer(n->rhs->ty)) {
            scale_reg("a0", ptr_elem_size(n->lhs->ty));
            emit("\tsub a0, a1, a0\n");
        } else {
            emit("\tsub a0, a1, a0\n");
        }
        break;
    case '*': emit("\tmul a0, a1, a0\n"); break;
    case '/': emit("\t%s a0, a1, a0\n", n->ty->is_unsigned ? "divu" : "div"); break;
    case '%': emit("\t%s a0, a1, a0\n", n->ty->is_unsigned ? "remu" : "rem"); break;
    case TK_SHL: emit("\tsll a0, a1, a0\n"); break;
    case TK_SHR: emit("\t%s a0, a1, a0\n", n->lhs->ty->is_unsigned ? "srl" : "sra"); break;
    case '&': emit("\tand a0, a1, a0\n"); break;
    case '|': emit("\tor a0, a1, a0\n"); break;
    case '^': emit("\txor a0, a1, a0\n"); break;
    case TK_EQ: emit("\txor a0, a1, a0\n\tseqz a0, a0\n"); break;
    case TK_NE: emit("\txor a0, a1, a0\n\tsnez a0, a0\n"); break;
    case '<': emit("\t%s a0, a1, a0\n", uns ? "sltu" : "slt"); break;
    case TK_LE:
        emit("\t%s a0, a0, a1\n\txori a0, a0, 1\n", uns ? "sltu" : "slt");
        break;
    case '>': emit("\t%s a0, a0, a1\n", uns ? "sltu" : "slt"); break;
    case TK_GE:
        emit("\t%s a0, a1, a0\n\txori a0, a0, 1\n", uns ? "sltu" : "slt");
        break;
    default:
        error("unsupported binary operator");
    }
}

static int count_args(Node *a)
{
    int n = 0;
    for (; a; a = a->next)
        n++;
    return n;
}

static void gen_call(Node *n)
{
    int nargs = count_args(n->args);
    int i;
    int pad;
    Node *a;

    if (n->name != NULL && strcmp(n->name, "__builtin_va_end") == 0)
        return;
    if (n->name != NULL && strcmp(n->name, "__builtin_va_start") == 0) {
        int np;
        int delta;
        if (g_cur_fn == NULL || g_cur_fn->va_area == NULL)
            error("va_start used outside a variadic function");
        np = g_cur_fn->ty->nparams;
        delta = g_cur_fn->va_area->offset - 8 * np;
        gen_addr(n->args);
        emit("\tmv a1, a0\n");
        if (delta >= -2048 && delta <= 2047) {
            emit("\taddi a0, s0, -%d\n", delta);
        } else {
            emit("\tli t0, %d\n\tsub a0, s0, t0\n", delta);
        }
        emit("\tsd a0, 0(a1)\n");
        return;
    }

    if (nargs > XARCH_MAX_ARGS)
        error("more than %d arguments are not supported (%s, %d)",
              XARCH_MAX_ARGS, n->name ? n->name : "indirect", nargs);
    {
        Node *argv[XARCH_MAX_ARGS];
        int k = 0;
        size_t extra;
        int stack_args = nargs > XARCH_ARG_REGS ? nargs - XARCH_ARG_REGS : 0;
        for (a = n->args; a != NULL && k < XARCH_MAX_ARGS; a = a->next)
            argv[k++] = a;
        /* 调用前会弹回 min(nargs,8) 个寄存器实参，pad 只需对齐真正留在栈上的槽 */
        pad = ((g_depth + stack_args) & 1) ? 8 : 0;
        if (pad) {
            emit("\taddi sp, sp, -8\n");
            g_depth++;
        }
        if (n->lhs == NULL && nargs > 0) {
            /* 直接调用：argv[0] 直接留在 a0，避免“压栈又立刻弹回” */
            for (i = nargs - 1; i >= 1; i--) {
                gen_expr(argv[i]);
                push();
            }
            gen_expr(argv[0]);
            for (i = 1; i < nargs && i < XARCH_ARG_REGS; i++)
                pop(g_argregs[i]);
        } else {
            for (i = nargs - 1; i >= 0; i--) {
                gen_expr(argv[i]);
                push();
            }
            if (n->lhs != NULL) {
                gen_expr(n->lhs);
                emit("\tmv t6, a0\n");
            }
            for (i = 0; i < nargs && i < XARCH_ARG_REGS; i++)
                pop(g_argregs[i]);
        }
        if (n->lhs != NULL) {
            emit("\tjalr ra, 0(t6)\n");
        } else {
            emit("\tcall %s\n", n->name);
        }
        extra = (size_t)stack_args + (pad ? 1u : 0u);
        if (extra != 0) {
            emit("\taddi sp, sp, %zu\n", extra * 8);
            g_depth -= (int)extra;
        }
    }
}

static void gen_expr(Node *n)
{
    int ok = 0;
    int64_t cv = eval_const(n, &ok);

    if (ok) {
        emit("\tli a0, %lld\n", (long long)cv);
        return;
    }

    switch (n->kind) {
    case ND_NUM:
        emit("\tli a0, %lld\n", (long long)n->val);
        return;
    case ND_STR:
        emit("\tla a0, .L.str.%lld\n", (long long)n->val);
        return;
    case ND_VAR:
        gen_addr(n);
        load(n->ty);
        return;
    case ND_ADDR:
        gen_addr(n->lhs);
        return;
    case ND_DEREF:
        gen_expr(n->lhs);
        load(n->ty);
        return;
    case ND_MEMBER:
        gen_addr(n);
        if (n->ty->kind != TY_ARRAY && n->ty->kind != TY_STRUCT &&
            n->ty->kind != TY_UNION)
            load(n->ty);
        return;
    case ND_VA_ARG:
        /* a0 -> va_list 变量：ap 指向 8 字节参数槽 */
        gen_addr(n->lhs);
        emit("\tmv t1, a0\n");
        emit("\tld t0, 0(a0)\n");
        emit("\tmv a0, t0\n");
        load(n->ty);
        emit("\tmv t2, a0\n");
        emit("\taddi t0, t0, 8\n");
        emit("\tsd t0, 0(t1)\n");
        emit("\tmv a0, t2\n");
        return;
    case ND_ASSIGN:
        if (n->ty->kind == TY_STRUCT || n->ty->kind == TY_UNION) {
            gen_struct_copy(n);
            return;
        }
        gen_addr(n->lhs);
        push();
        gen_expr(n->rhs);
        pop("a1");
        store(n->ty);
        gen_cast(n->ty);
        return;
    case ND_OPASSIGN:
        gen_addr(n->lhs);
        push();
        load(n->ty);
        push();
        gen_expr(n->rhs);
        pop("a1");
        if ((n->op == '+' || n->op == '-') && n->lhs->ty->kind == TY_PTR)
            scale_reg("a0", ptr_elem_size(n->lhs->ty));
        switch (n->op) {
        case '+': emit("\tadd a0, a1, a0\n"); break;
        case '-': emit("\tsub a0, a1, a0\n"); break;
        case '*': emit("\tmul a0, a1, a0\n"); break;
        case '/':
            emit("\t%s a0, a1, a0\n",
                 n->lhs->ty->is_unsigned ? "divu" : "div");
            break;
        case '%':
            emit("\t%s a0, a1, a0\n",
                 n->lhs->ty->is_unsigned ? "remu" : "rem");
            break;
        case '&': emit("\tand a0, a1, a0\n"); break;
        case '|': emit("\tor a0, a1, a0\n"); break;
        case '^': emit("\txor a0, a1, a0\n"); break;
        case TK_SHL: emit("\tsll a0, a1, a0\n"); break;
        case TK_SHR:
            emit("\t%s a0, a1, a0\n",
                 n->lhs->ty->is_unsigned ? "srl" : "sra");
            break;
        default: error("bad compound assignment");
        }
        pop("a1");
        store(n->ty);
        gen_cast(n->ty);
        return;
    case ND_PREINC:
    case ND_PREDEC: {
        int step = ptr_elem_size(n->lhs->ty);
        gen_addr(n->lhs);
        push();
        load(n->ty);
        add_const("a0", n->kind == ND_PREINC ? step : -step);
        pop("a1");
        store(n->ty);
        gen_cast(n->ty);
        return;
    }
    case ND_POSTINC:
    case ND_POSTDEC: {
        int step = ptr_elem_size(n->lhs->ty);
        gen_addr(n->lhs);
        push();
        load(n->ty);
        add_const("a0", n->kind == ND_POSTINC ? step : -step);
        pop("a1");
        store(n->ty);
        add_const("a0", n->kind == ND_POSTINC ? -step : step);
        gen_cast(n->ty);
        return;
    }
    case ND_BIN:
        gen_binop(n);
        return;
    case ND_UNARY:
        gen_expr(n->lhs);
        switch (n->op) {
        case '-': emit("\tneg a0, a0\n"); break;
        case '!': emit("\tseqz a0, a0\n"); break;
        case '~': emit("\tnot a0, a0\n"); break;
        default: error("bad unary");
        }
        return;
    case ND_CALL:
        gen_call(n);
        return;
    case ND_CAST:
        gen_expr(n->lhs);
        gen_cast(n->ty);
        return;
    case ND_SIZEOF:
        emit("\tli a0, %lld\n", (long long)n->val);
        return;
    case ND_COND: {
        int l_else = g_label++;
        int l_end = g_label++;
        branch_if_zero(n->cond, "else", l_else);
        gen_expr(n->then);
        emit("\tj .L.end.%d\n", l_end);
        emit(".L.else.%d:\n", l_else);
        gen_expr(n->els);
        emit(".L.end.%d:\n", l_end);
        return;
    }
    case ND_COMMA:
        gen_expr(n->lhs);
        gen_expr(n->rhs);
        return;
    default:
        if (ok) {
            emit("\tli a0, %lld\n", (long long)cv);
            return;
        }
        error("unsupported expression");
    }
}

/*
 * 条件跳转可能跨越较大的循环体；RISC-V B 型指令只有 ±4 KiB，
 * 而 xarch 指令带 16-bit 前缀（6 字节），所以要展开为
 *   反向短跳 + j（JAL，±1 MiB）。
 */
static void branch_if_zero(Node *cond, const char *kind, int label)
{
    int ok = 0;
    int64_t v = eval_const(cond, &ok);
    int l;
    if (ok) {
        if (v == 0)
            emit("\tj .L.%s.%d\n", kind, label);
        return;
    }
    gen_expr(cond);
    l = g_label++;
    emit("\tbnez a0, .L.br.%d\n", l);
    emit("\tj .L.%s.%d\n", kind, label);
    emit(".L.br.%d:\n", l);
}

static void branch_if_nonzero(Node *cond, const char *kind, int label)
{
    int ok = 0;
    int64_t v = eval_const(cond, &ok);
    int l;
    if (ok) {
        if (v != 0)
            emit("\tj .L.%s.%d\n", kind, label);
        return;
    }
    gen_expr(cond);
    l = g_label++;
    emit("\tbeqz a0, .L.br.%d\n", l);
    emit("\tj .L.%s.%d\n", kind, label);
    emit(".L.br.%d:\n", l);
}

static void gen_stmt(Node *n)
{
    if (n == NULL)
        return;
    if (n->kind != ND_BLOCK)
        dbg_mark_line(n->line);
    switch (n->kind) {
    case ND_BLOCK: {
        Node *p;
        for (p = n->body; p; p = p->next)
            gen_stmt(p);
        return;
    }
    case ND_EXPR_STMT:
        gen_expr(n->lhs);
        return;
    case ND_DECL:
        if (n->var->is_local) {
            if (n->val == 1) {
                emit_local_addr(n->var->offset);
                emit("\tli a1, 0\n");
                emit("\tli a2, %zu\n", n->var->ty->size);
                emit("\tcall memset\n");
            } else if (n->lhs != NULL) {
                if (n->var->ty->kind == TY_STRUCT || n->var->ty->kind == TY_UNION) {
                    Node v, a;
                    memset(&v, 0, sizeof(v));
                    v.kind = ND_VAR;
                    v.var = n->var;
                    v.ty = n->var->ty;
                    memset(&a, 0, sizeof(a));
                    a.kind = ND_ASSIGN;
                    a.lhs = &v;
                    a.rhs = n->lhs;
                    a.ty = n->var->ty;
                    gen_struct_copy(&a);
                } else {
                    emit_local_addr(n->var->offset);
                    push();
                    gen_expr(n->lhs);
                    pop("a1");
                    store(n->var->ty);
                }
            } else if (n->name != NULL) {
                size_t i;
                size_t slen = strlen(n->name);
                emit_local_addr(n->var->offset);
                for (i = 0; i < n->var->ty->size; i++) {
                    unsigned char ch = (i < slen) ? (unsigned char)n->name[i] : 0;
                    emit("\tli t0, %u\n", ch);
                    if (i <= 2047) {
                        emit("\taddi t1, a0, %zu\n\tsb t0, 0(t1)\n", i);
                    } else {
                        emit("\tli t1, %zu\n\tadd t1, a0, t1\n\tsb t0, 0(t1)\n", i);
                    }
                }
            }
        }
        return;
    case ND_RETURN:
        if (n->lhs != NULL)
            gen_expr(n->lhs);
        if (g_cur_fn != NULL && g_cur_fn->ty != NULL && g_cur_fn->ty->ret != NULL)
            gen_cast(g_cur_fn->ty->ret);
        emit("\tj .L.return.%d\n", g_return_label);
        return;
    case ND_IF: {
        int l_else = g_label++;
        int l_end = g_label++;
        branch_if_zero(n->cond, "else", l_else);
        gen_stmt(n->then);
        emit("\tj .L.end.%d\n", l_end);
        emit(".L.else.%d:\n", l_else);
        if (n->els) gen_stmt(n->els);
        emit(".L.end.%d:\n", l_end);
        return;
    }
    case ND_WHILE: {
        int l_begin = g_label++;
        int l_cont = g_label++;
        int l_end = g_label++;
        int ob = g_break_label, oc = g_cont_label;
        g_break_label = l_end;
        g_cont_label = l_cont;
        emit(".L.begin.%d:\n", l_begin);
        branch_if_zero(n->cond, "end", l_end);
        gen_stmt(n->body);
        emit(".L.cont.%d:\n", l_cont);
        emit("\tj .L.begin.%d\n", l_begin);
        emit(".L.end.%d:\n", l_end);
        g_break_label = ob;
        g_cont_label = oc;
        return;
    }
    case ND_FOR: {
        int l_begin = g_label++;
        int l_end = g_label++;
        int l_cont = g_label++;
        int ob = g_break_label, oc = g_cont_label;
        g_break_label = l_end;
        g_cont_label = l_cont;
        if (n->init) gen_stmt(n->init);
        emit(".L.begin.%d:\n", l_begin);
        if (n->cond)
            branch_if_zero(n->cond, "end", l_end);
        gen_stmt(n->body);
        emit(".L.cont.%d:\n", l_cont);
        if (n->inc) gen_expr(n->inc);
        emit("\tj .L.begin.%d\n", l_begin);
        emit(".L.end.%d:\n", l_end);
        g_break_label = ob;
        g_cont_label = oc;
        return;
    }
    case ND_DO: {
        int l_begin = g_label++;
        int l_end = g_label++;
        int l_cont = g_label++;
        int ob = g_break_label, oc = g_cont_label;
        g_break_label = l_end;
        g_cont_label = l_cont;
        emit(".L.begin.%d:\n", l_begin);
        gen_stmt(n->body);
        emit(".L.cont.%d:\n", l_cont);
        branch_if_nonzero(n->cond, "begin", l_begin);
        emit(".L.end.%d:\n", l_end);
        g_break_label = ob;
        g_cont_label = oc;
        return;
    }
    case ND_BREAK:
        emit("\tj .L.end.%d\n", g_break_label);
        return;
    case ND_CONTINUE:
        emit("\tj .L.cont.%d\n", g_cont_label);
        return;
    default:
        gen_expr(n);
        return;
    }
}

static int node_has_call(Node *n)
{
    for (; n != NULL; n = n->next) {
        if (n->kind == ND_CALL)
            return 1;
        /* {0} 局部初始化会展开为 call memset */
        if (n->kind == ND_DECL && n->val == 1 &&
            n->var != NULL && n->var->is_local)
            return 1;
        if (node_has_call(n->lhs) || node_has_call(n->rhs) ||
            node_has_call(n->cond) || node_has_call(n->then) ||
            node_has_call(n->els) || node_has_call(n->init) ||
            node_has_call(n->inc) || node_has_call(n->body) ||
            node_has_call(n->args))
            return 1;
    }
    return 0;
}

static void gen_function(Function *fn)
{
    int i;
    int has_call = node_has_call(fn->body);
    emit("\n");
    if (!fn->is_static)
        emit("\t.globl %s\n", fn->name);
    emit("\t.type %s, @function\n", fn->name);
    emit("%s:\n", fn->name);
    emit("\taddi sp, sp, -16\n");
    if (has_call)
        emit("\tsd ra, 8(sp)\n");
    emit("\tsd s0, 0(sp)\n");
    emit("\tmv s0, sp\n");
    if (fn->stack_size > 0)
        emit_frame_alloc(fn->stack_size);

    {
        if (fn->va_area != NULL) {
            int base = fn->va_area->offset;
            for (i = 0; i < XARCH_ARG_REGS; i++)
                emit_store_local(base - 8 * i, g_argregs[i]);
            /* 把栈上的第 9 个及之后的实参复制进连续 va 区（最多 16 个）。 */
            for (i = 0; i < 16; i++) {
                emit("\tld t0, %d(s0)\n", 16 + 8 * i);
                emit_store_local(base - 64 - 8 * i, "t0");
            }
        }
        for (i = 0; i < fn->ty->nparams; i++) {
            if (i < XARCH_ARG_REGS) {
                emit_store_local(fn->param_vars[i]->offset, g_argregs[i]);
            } else {
                emit("\tld t0, %d(s0)\n", 16 + (i - XARCH_ARG_REGS) * 8);
                emit_store_local(fn->param_vars[i]->offset, "t0");
            }
        }
    }

    g_return_label = g_label++;
    fn->dbg_end_label = g_label++;
    g_cur_fn = fn;
    g_depth = 0;
    gen_stmt(fn->body);
    if (g_depth != 0)
        error("stack depth leak in %s (%d)", fn->name, g_depth);
    emit(".L.return.%d:\n", g_return_label);
    emit("\tmv sp, s0\n");
    if (has_call)
        emit("\tld ra, 8(sp)\n");
    emit("\tld s0, 0(sp)\n\taddi sp, sp, 16\n\tret\n");
    emit(".L.dbg.end.%d:\n", fn->dbg_end_label);
    /* 记录函数体字节大小，供汇编器写入 ELF 符号表 st_size。 */
    emit("\t.size %s, .-%s\n", fn->name, fn->name);
}

static void emit_zero_bytes(size_t n)
{
    if (n != 0)
        emit("\t.zero %zu\n", n);
}

static void emit_init(Type *ty, Init *in);

static void emit_init_list(Type *ty, Init *in)
{
    if (ty->kind == TY_ARRAY) {
        size_t i;
        size_t n = ty->array_len;
        if (ty->base->kind == TY_CHAR && in != NULL && in->kind == 2) {
            size_t len = strlen(in->str);
            size_t k;
            if (len > n)
                len = n;
            if (len > 0) {
                emit("\t.byte ");
                for (k = 0; k < len; k++)
                    emit("%u, ", (unsigned char)in->str[k]);
                emit("0\n");
            }
            emit_zero_bytes(n - (len < n ? len + 1 : len));
            return;
        }
        for (i = 0; i < n; i++)
            emit_init(ty->base,
                      (in != NULL && in->kind == 3 && i < (size_t)in->n) ?
                      in->kids[i] : NULL);
        return;
    }
    if (ty->kind == TY_STRUCT) {
        size_t cur = 0;
        int i;
        int n = member_count(ty);
        for (i = 0; i < n; i++) {
            Member *m = nth_member(ty, i);
            if (m == NULL)
                break;
            if (m->offset > cur)
                emit_zero_bytes(m->offset - cur);
            emit_init(m->ty,
                      (in != NULL && in->kind == 3 && i < in->n) ?
                      in->kids[i] : NULL);
            cur = m->offset + m->ty->size;
        }
        if (ty->size > cur)
            emit_zero_bytes(ty->size - cur);
        return;
    }
    if (ty->kind == TY_UNION) {
        Member *m = nth_member(ty, 0);
        if (m != NULL)
            emit_init(m->ty, (in != NULL && in->kind == 3 && in->n > 0) ?
                      in->kids[0] : NULL);
        return;
    }
    emit_zero_bytes(ty->size);
}

static void emit_init(Type *ty, Init *in)
{
    if (ty->kind == TY_ARRAY || ty->kind == TY_STRUCT ||
        ty->kind == TY_UNION) {
        if (in != NULL && in->kind != 0 && in->kind != 3) {
            emit_init_list(ty, in);
            return;
        }
        if (in != NULL && in->kind == 0) {
            emit_zero_bytes(ty->size);
            return;
        }
        emit_init_list(ty, in);
        return;
    }
    if (ty->kind == TY_PTR) {
        if (in != NULL && in->kind == 2) {
            int id = intern_string(in->str);
            emit("\t.quad .L.str.%d\n", id);
            return;
        }
        if (in != NULL && in->kind == 1) {
            emit("\t.quad %s\n", in->sym);
            return;
        }
        emit("\t.quad %lld\n", (long long)(in != NULL ? in->val : 0));
        return;
    }
    {
        int64_t v = (in != NULL && in->kind == 0) ? in->val : 0;
        if (ty->kind == TY_BOOL)
            v = (v != 0) ? 1 : 0;
        if (ty->size == 1)
            emit("\t.byte %lld\n", (long long)v);
        else if (ty->size == 2)
            emit("\t.short %lld\n", (long long)v);
        else if (ty->size == 4)
            emit("\t.word %lld\n", (long long)v);
        else
            emit("\t.quad %lld\n", (long long)v);
    }
}

static void gen_globals(void)
{
    Var *v;
    emit("\n\t.data\n");
    for (v = g_globals; v; v = v->next) {
        if (v->is_extern || (v->ty->kind == TY_FUNC))
            continue;
        if (v->init_str != NULL) {
            size_t len = strlen(v->init_str) + 1;
            size_t i;
            if (!v->is_static)
                emit("\t.globl %s\n", v->name);
            emit("\t.type %s, @object\n", v->name);
            emit("%s:\n\t.byte ", v->name);
            for (i = 0; i + 1 < len; i++)
                emit("%u, ", (unsigned char)v->init_str[i]);
            emit("0\n");
            if (v->ty->size > len)
                emit("\t.zero %zu\n", v->ty->size - len);
            emit("\t.size %s, %zu\n", v->name, v->ty->size);
        } else if (v->has_init_str) {
            if (!v->is_static)
                emit("\t.globl %s\n", v->name);
            emit("\t.type %s, @object\n", v->name);
            emit("%s:\n\t.quad .L.str.%d\n", v->name, v->init_str_id);
            emit("\t.size %s, %zu\n", v->name, v->ty->size);
        } else if (v->init != NULL) {
            if (!v->is_static)
                emit("\t.globl %s\n", v->name);
            emit("\t.type %s, @object\n", v->name);
            emit("%s:\n", v->name);
            emit_init(v->ty, v->init);
            emit("\t.size %s, %zu\n", v->name, v->ty->size);
        } else if (v->init_zero) {
            if (!v->is_static)
                emit("\t.globl %s\n", v->name);
            emit("\t.type %s, @object\n", v->name);
            emit("%s:\n\t.zero %zu\n", v->name, v->ty->size);
            emit("\t.size %s, %zu\n", v->name, v->ty->size);
        } else if (v->is_defined) {
            if (v->ty->kind == TY_STRUCT || v->ty->kind == TY_UNION)
                error("struct/union global initializer is not supported");
            if (!v->is_static)
                emit("\t.globl %s\n", v->name);
            emit("\t.type %s, @object\n", v->name);
            emit("%s:\n", v->name);
            int64_t iv = (v->ty->kind == TY_BOOL) ? (v->init_val != 0 ? 1 : 0) : v->init_val;
            if (v->ty->size == 1)
                emit("\t.byte %lld\n", (long long)iv);
            else if (v->ty->size == 2)
                emit("\t.short %lld\n", (long long)iv);
            else if (v->ty->size == 4)
                emit("\t.word %lld\n", (long long)iv);
            else
                emit("\t.quad %lld\n", (long long)iv);
            emit("\t.size %s, %zu\n", v->name, v->ty->size);
        }
    }
    emit("\n\t.bss\n");
    for (v = g_globals; v; v = v->next) {
        if (v->is_extern || v->is_defined || v->init_str != NULL ||
            v->init_zero || v->init != NULL || v->ty->kind == TY_FUNC)
            continue;
        if (!v->is_static)
            emit("\t.globl %s\n", v->name);
        emit("\t.type %s, @object\n", v->name);
        emit("\t.align 3\n%s:\n\t.zero %zu\n", v->name, v->ty->size);
        emit("\t.size %s, %zu\n", v->name, v->ty->size);
    }
}

/* 字符串字面量收集 */
typedef struct StrLit StrLit;
struct StrLit {
    int id;
    char *data;
    StrLit *next;
};
static StrLit *g_strlits;

static int intern_string(const char *s)
{
    StrLit *lit = xmalloc(sizeof(*lit));
    lit->id = g_str_id++;
    lit->data = xstrdup(s);
    lit->next = g_strlits;
    g_strlits = lit;
    return lit->id;
}

static void collect_strings(Node *n)
{
    if (n == NULL) return;
    if (n->kind == ND_STR) {
        StrLit *s = xmalloc(sizeof(*s));
        s->id = (int)n->val;
        s->data = n->name;
        s->next = g_strlits;
        g_strlits = s;
    }
    collect_strings(n->lhs);
    collect_strings(n->rhs);
    collect_strings(n->cond);
    collect_strings(n->then);
    collect_strings(n->els);
    collect_strings(n->init);
    collect_strings(n->inc);
    collect_strings(n->body);
    collect_strings(n->next);
    collect_strings(n->args);
}

static void gen_strings(void)
{
    StrLit *s;
    emit("\n\t.rodata\n");
    for (s = g_strlits; s; s = s->next) {
        size_t i;
        emit(".L.str.%d:\n\t.byte ", s->id);
        for (i = 0; i < strlen(s->data); i++)
            emit("%u, ", (unsigned char)s->data[i]);
        emit("0\n");
    }
}

/* ---------------- DWARF ----------------
 * 生成 DWARF v5 的最小可用子集：
 *   .debug_abbrev：CU/函数/变量/基础类型的 abbrev；
 *   .debug_info  ：CU DIE、子程序 DIE、形参/局部变量 DIE；
 *   .debug_str   ：名字字符串；
 *   .debug_line  ：语句行号表（由代码生成阶段记录）。
 * 地址使用节内偏移/重定位，链接器负责修正。
 */
static Type **g_dbg_types;
static int g_ndbg_types;
static int g_capdbg_types;

static int dbg_type_id(Type *t)
{
    int i;
    int id;
    if (t == NULL)
        return -1;
    for (i = 0; i < g_ndbg_types; i++)
        if (g_dbg_types[i] == t)
            return i;
    if (g_ndbg_types == g_capdbg_types) {
        g_capdbg_types = g_capdbg_types ? g_capdbg_types * 2 : 32;
        g_dbg_types = xrealloc(g_dbg_types,
                               sizeof(Type *) * (size_t)g_capdbg_types);
    }
    id = g_ndbg_types++;
    g_dbg_types[id] = t;
    if (t->kind == TY_PTR || t->kind == TY_ARRAY)
        (void)dbg_type_id(t->base);
    else if (t->kind == TY_FUNC) {
        int k;
        (void)dbg_type_id(t->ret);
        for (k = 0; k < t->nparams; k++)
            (void)dbg_type_id(t->params[k]);
    } else if (t->kind == TY_STRUCT || t->kind == TY_UNION) {
        Member *m;
        for (m = t->members; m != NULL; m = m->next)
            (void)dbg_type_id(m->ty);
    }
    return id;
}

static int sleb_len(int64_t v)
{
    int n = 1;
    for (;;) {
        int64_t shift = v >> 7;
        int sign = (v >> 6) & 1;
        if ((shift == 0 && sign == 0) || (shift == -1 && sign == 1))
            break;
        v = shift;
        n++;
    }
    return n;
}

static const char *dbg_type_name(Type *t)
{
    if (t == NULL)
        return "";
    if (t->kind == TY_VOID) return "void";
    if (t->kind == TY_BOOL) return "_Bool";
    if (t->kind == TY_CHAR) return "char";
    if (t->kind == TY_SHORT) return "short";
    if (t->kind == TY_INT) return "int";
    if (t->kind == TY_LONG) return "long";
    if ((t->kind == TY_STRUCT || t->kind == TY_UNION) && t->tag_name != NULL)
        return t->tag_name;
    return "";
}

static int dbg_base_encoding(Type *t)
{
    if (t->kind == TY_BOOL) return 2;
    if (t->kind == TY_CHAR) return t->is_unsigned ? 8 : 6;
    return t->is_unsigned ? 7 : 5;
}

static int dbg_is_param(Function *fn, Var *v)
{
    int i;
    for (i = 0; i < fn->ty->nparams; i++)
        if (fn->param_vars[i] == v)
            return 1;
    return 0;
}

static void dbg_emit_location(int offset)
{
    int64_t v = -(int64_t)offset;
    emit("\t.uleb128 %d\n", 1 + sleb_len(v));
    emit("\t.byte 0x91\n");
    emit("\t.sleb128 %lld\n", (long long)v);
}

/* 生成 DWARF v5 各调试节；仅在 -g 时调用。
 * 先把所有局部变量类型登记到 g_dbg_types，再依次输出 abbrev/info/str/line。 */
static void gen_dwarf(const char *path)
{
    Function *fn;
    int n = 0;
    int fidx;
    int id;
    int i;

    for (fn = g_funcs; fn != NULL; fn = fn->next)
        n++;
    if (n == 0)
        return;

    g_dbg_types = NULL;
    g_ndbg_types = 0;
    g_capdbg_types = 0;
    for (fn = g_funcs; fn != NULL; fn = fn->next) {
        for (i = 0; i < fn->nvars; i++) {
            Var *v = fn->vars[i];
            if (strcmp(v->name, "__va_area") == 0)
                continue;
            (void)dbg_type_id(v->ty);
        }
    }

    /* .debug_abbrev */
    emit("\n\t.section .debug_abbrev\n");
    emit("\t.uleb128 1\n\t.uleb128 0x11\n\t.uleb128 1\n");
    emit("\t.uleb128 0x03\n\t.uleb128 0x0e\n");
    emit("\t.uleb128 0x25\n\t.uleb128 0x0e\n");
    emit("\t.uleb128 0x13\n\t.uleb128 0x0b\n");
    emit("\t.uleb128 0x1b\n\t.uleb128 0x0e\n");
    emit("\t.uleb128 0x10\n\t.uleb128 0x17\n");
    emit("\t.uleb128 0x11\n\t.uleb128 0x01\n");
    emit("\t.uleb128 0x12\n\t.uleb128 0x01\n\t.uleb128 0\n\t.uleb128 0\n");
    emit("\t.uleb128 2\n\t.uleb128 0x2e\n\t.uleb128 1\n");
    emit("\t.uleb128 0x03\n\t.uleb128 0x0e\n");
    emit("\t.uleb128 0x11\n\t.uleb128 0x01\n");
    emit("\t.uleb128 0x12\n\t.uleb128 0x01\n");
    emit("\t.uleb128 0x3f\n\t.uleb128 0x0c\n");
    emit("\t.uleb128 0x40\n\t.uleb128 0x18\n\t.uleb128 0\n\t.uleb128 0\n");
    emit("\t.uleb128 3\n\t.uleb128 0x24\n\t.uleb128 0\n");
    emit("\t.uleb128 0x03\n\t.uleb128 0x0e\n");
    emit("\t.uleb128 0x3e\n\t.uleb128 0x0b\n");
    emit("\t.uleb128 0x0b\n\t.uleb128 0x0b\n\t.uleb128 0\n\t.uleb128 0\n");
    emit("\t.uleb128 4\n\t.uleb128 0x0f\n\t.uleb128 0\n");
    emit("\t.uleb128 0x49\n\t.uleb128 0x13\n");
    emit("\t.uleb128 0x0b\n\t.uleb128 0x0b\n\t.uleb128 0\n\t.uleb128 0\n");
    emit("\t.uleb128 5\n\t.uleb128 0x01\n\t.uleb128 1\n");
    emit("\t.uleb128 0x49\n\t.uleb128 0x13\n\t.uleb128 0\n\t.uleb128 0\n");
    emit("\t.uleb128 6\n\t.uleb128 0x21\n\t.uleb128 0\n");
    emit("\t.uleb128 0x37\n\t.uleb128 0x06\n\t.uleb128 0\n\t.uleb128 0\n");
    emit("\t.uleb128 7\n\t.uleb128 0x13\n\t.uleb128 1\n");
    emit("\t.uleb128 0x03\n\t.uleb128 0x0e\n");
    emit("\t.uleb128 0x0b\n\t.uleb128 0x06\n\t.uleb128 0\n\t.uleb128 0\n");
    emit("\t.uleb128 8\n\t.uleb128 0x0d\n\t.uleb128 0\n");
    emit("\t.uleb128 0x03\n\t.uleb128 0x0e\n");
    emit("\t.uleb128 0x49\n\t.uleb128 0x13\n");
    emit("\t.uleb128 0x38\n\t.uleb128 0x06\n\t.uleb128 0\n\t.uleb128 0\n");
    emit("\t.uleb128 9\n\t.uleb128 0x17\n\t.uleb128 1\n");
    emit("\t.uleb128 0x03\n\t.uleb128 0x0e\n");
    emit("\t.uleb128 0x0b\n\t.uleb128 0x06\n\t.uleb128 0\n\t.uleb128 0\n");
    emit("\t.uleb128 10\n\t.uleb128 0x05\n\t.uleb128 0\n");
    emit("\t.uleb128 0x03\n\t.uleb128 0x0e\n");
    emit("\t.uleb128 0x49\n\t.uleb128 0x13\n");
    emit("\t.uleb128 0x02\n\t.uleb128 0x18\n\t.uleb128 0\n\t.uleb128 0\n");
    emit("\t.uleb128 11\n\t.uleb128 0x34\n\t.uleb128 0\n");
    emit("\t.uleb128 0x03\n\t.uleb128 0x0e\n");
    emit("\t.uleb128 0x49\n\t.uleb128 0x13\n");
    emit("\t.uleb128 0x02\n\t.uleb128 0x18\n\t.uleb128 0\n\t.uleb128 0\n");
    emit("\t.uleb128 12\n\t.uleb128 0x15\n\t.uleb128 0\n");
    emit("\t.uleb128 0x49\n\t.uleb128 0x13\n\t.uleb128 0\n\t.uleb128 0\n");
    emit("\t.uleb128 13\n\t.uleb128 0x3b\n\t.uleb128 0\n");
    emit("\t.uleb128 0x03\n\t.uleb128 0x0e\n\t.uleb128 0\n\t.uleb128 0\n");
    emit("\t.uleb128 0\n");

    /* .debug_str */
    emit("\n\t.section .debug_str\n");
    emit(".L.dbg.str.file:\n\t.asciz \"%s\"\n", path);
    emit(".L.dbg.str.empty:\n\t.asciz \"\"\n");
    emit(".L.dbg.str.producer:\n\t.asciz \"xarch-cc1\"\n");
    emit(".L.dbg.str.compdir:\n\t.asciz \".\"\n");
    fidx = 0;
    for (fn = g_funcs; fn != NULL; fn = fn->next) {
        emit(".L.dbg.str.fn.%d:\n\t.asciz \"%s\"\n", fidx, fn->name);
        for (i = 0; i < fn->nvars; i++) {
            Var *v = fn->vars[i];
            if (strcmp(v->name, "__va_area") == 0)
                continue;
            emit(".L.dbg.str.var.%d.%d:\n\t.asciz \"%s\"\n",
                 fidx, i, v->name);
        }
        fidx++;
    }
    for (id = 0; id < g_ndbg_types; id++) {
        Type *t = g_dbg_types[id];
        const char *nm = dbg_type_name(t);
        if (t->kind == TY_STRUCT || t->kind == TY_UNION) {
            int mi;
            int mn = member_count(t);
            for (mi = 0; mi < mn; mi++) {
                Member *m = nth_member(t, mi);
                if (m != NULL)
                    emit(".L.dbg.str.mem.%d.%d:\n\t.asciz \"%s\"\n",
                         id, mi, m->name);
            }
        }
        emit(".L.dbg.str.ty.%d:\n\t.asciz \"%s\"\n", id, nm);
    }

    /* .debug_info (DWARF v5) */
    emit("\n\t.section .debug_info\n");
    emit(".L.dbg.info_unit:\n");
    emit("\t.long .L.dbg.info_end - .L.dbg.info_start\n");
    emit(".L.dbg.info_start:\n");
    emit("\t.short 5\n\t.byte 1\n\t.byte 8\n\t.long 0\n");
    emit("\t.uleb128 1\n");
    emit("\t.long .L.dbg.str.file\n");
    emit("\t.long .L.dbg.str.producer\n");
    emit("\t.byte 12\n");
    emit("\t.long .L.dbg.str.compdir\n");
    emit("\t.long .L.dbg.line_unit\n");
    emit("\t.quad .L.dbg.text_start\n");
    emit("\t.quad .L.dbg.text_end\n");

    for (id = 0; id < g_ndbg_types; id++) {
        Type *t = g_dbg_types[id];
        emit(".L.dbg.ty.%d:\n", id);
        if (t->kind == TY_VOID) {
            emit("\t.uleb128 13\n\t.long .L.dbg.str.ty.%d\n", id);
        } else if (t->kind == TY_BOOL || t->kind == TY_CHAR ||
                   t->kind == TY_SHORT || t->kind == TY_INT ||
                   t->kind == TY_LONG) {
            emit("\t.uleb128 3\n\t.long .L.dbg.str.ty.%d\n", id);
            emit("\t.byte %d\n", dbg_base_encoding(t));
            emit("\t.byte %zu\n", t->size);
        } else if (t->kind == TY_PTR) {
            emit("\t.uleb128 4\n");
            emit("\t.long .L.dbg.ty.%d\n", dbg_type_id(t->base));
            emit("\t.byte %zu\n", t->size);
        } else if (t->kind == TY_ARRAY) {
            emit("\t.uleb128 5\n");
            emit("\t.long .L.dbg.ty.%d\n", dbg_type_id(t->base));
            emit("\t.uleb128 6\n\t.long %zu\n", t->array_len);
            emit("\t.byte 0\n");
        } else if (t->kind == TY_STRUCT || t->kind == TY_UNION) {
            int mi;
            int mn = member_count(t);
            emit("\t.uleb128 %d\n", t->kind == TY_UNION ? 9 : 7);
            emit("\t.long .L.dbg.str.ty.%d\n", id);
            emit("\t.long %zu\n", t->size);
            for (mi = 0; mi < mn; mi++) {
                Member *m = nth_member(t, mi);
                emit("\t.uleb128 8\n");
                emit("\t.long .L.dbg.str.mem.%d.%d\n", id, mi);
                emit("\t.long .L.dbg.ty.%d\n", dbg_type_id(m->ty));
                emit("\t.long %zu\n", m->offset);
            }
            emit("\t.byte 0\n");
        } else if (t->kind == TY_FUNC) {
            emit("\t.uleb128 12\n");
            emit("\t.long .L.dbg.ty.%d\n", dbg_type_id(t->ret));
        } else {
            emit("\t.uleb128 13\n\t.long .L.dbg.str.empty\n");
        }
    }

    fidx = 0;
    for (fn = g_funcs; fn != NULL; fn = fn->next) {
        emit("\t.uleb128 2\n");
        emit("\t.long .L.dbg.str.fn.%d\n", fidx);
        emit("\t.quad %s\n", fn->name);
        emit("\t.quad .L.dbg.end.%d\n", fn->dbg_end_label);
        emit("\t.byte %d\n", fn->is_static ? 0 : 1);
        emit("\t.uleb128 2\n\t.byte 0x78\n\t.sleb128 0\n");
        for (i = 0; i < fn->nvars; i++) {
            Var *v = fn->vars[i];
            if (strcmp(v->name, "__va_area") == 0)
                continue;
            emit("\t.uleb128 %d\n", dbg_is_param(fn, v) ? 10 : 11);
            emit("\t.long .L.dbg.str.var.%d.%d\n", fidx, i);
            emit("\t.long .L.dbg.ty.%d\n", dbg_type_id(v->ty));
            dbg_emit_location(v->offset);
        }
        emit("\t.byte 0\n");
        fidx++;
    }
    emit("\t.byte 0\n");
    emit(".L.dbg.info_end:\n");

    /* .debug_line (DWARF v5) */
    emit("\n\t.section .debug_line\n");
    emit(".L.dbg.line_unit:\n");
    emit("\t.long .L.dbg.line_end - .L.dbg.line_start\n");
    emit(".L.dbg.line_start:\n");
    emit("\t.short 5\n");
    emit("\t.byte 8\n");   /* address_size */
    emit("\t.byte 0\n");   /* segment_selector_size */
    emit("\t.long .L.dbg.line_hdr_end - .L.dbg.line_prog\n");
    emit(".L.dbg.line_prog:\n");
    emit("\t.byte 1\n\t.byte 1\n\t.byte 1\n");
    emit("\t.byte 251\n\t.byte 14\n\t.byte 13\n");
    emit("\t.byte 0,1,1,1,1,0,0,0,1,0,0,1\n");
    emit("\t.byte 0\n");        /* directory_entry_format_count */
    emit("\t.uleb128 0\n");     /* directories_count */
    emit("\t.byte 1\n");        /* file_name_entry_format_count */
    emit("\t.uleb128 1\n\t.uleb128 8\n"); /* path, DW_FORM_string */
    emit("\t.uleb128 2\n");     /* file_names_count（0/1 均指向主文件） */
    emit("\t.asciz \"%s\"\n", path);
    emit("\t.asciz \"%s\"\n", path);
    emit(".L.dbg.line_hdr_end:\n");
    {
        DbgLine *e;
        int cur_line = 1;
        if (g_dbg_line_head == NULL) {
            emit("\t.byte 0\n\t.uleb128 9\n\t.byte 2\n");
            emit("\t.quad .L.dbg.text_start\n");
            emit("\t.byte 3\n\t.sleb128 0\n");
            emit("\t.byte 1\n");
        }
        for (e = g_dbg_line_head; e != NULL; e = e->next) {
            emit("\t.byte 0\n\t.uleb128 9\n\t.byte 2\n");
            emit("\t.quad .L.dbg.loc.%d\n", e->label);
            if (e->line != cur_line) {
                emit("\t.byte 3\n\t.sleb128 %d\n", e->line - cur_line);
                cur_line = e->line;
            }
            emit("\t.byte 1\n");
        }
        emit("\t.byte 0\n\t.uleb128 9\n\t.byte 2\n");
        emit("\t.quad .L.dbg.text_end\n");
        emit("\t.byte 0\n\t.uleb128 1\n\t.byte 1\n");
    }
    emit(".L.dbg.line_end:\n");
}

static void gen_attrs(void)
{
    AttrFn *a;
    int any = 0;
    for (a = g_attr_fns; a != NULL; a = a->next)
        any = 1;
    if (!any)
        return;
    emit("\n\t.section .init_array\n\t.balign 8\n");
    for (a = g_attr_fns; a != NULL; a = a->next)
        if (a->kind == 0)
            emit("\t.quad %s\n", a->name);
    emit("\n\t.section .fini_array\n\t.balign 8\n");
    for (a = g_attr_fns; a != NULL; a = a->next)
        if (a->kind == 1)
            emit("\t.quad %s\n", a->name);
    emit("\t.text\n");
}

/* ---------------- 编译入口 ---------------- */

typedef struct {
    char **include_dirs;
    int n_include;
    char **sysdirs;          /* -isystem */
    int n_sysdirs;
    char **defines;
    int n_defines;
    char **undefs;
    int n_undefs;
    const char *prefix;      /* nop/zero/none */
    const char *factor;
    int preprocess_only;
    int debug;
    int dep_mode;            /* 0=off 1=-M 2=-MM 3=-MD 4=-MMD */
    int dep_phony;           /* -MP */
    const char *dep_file;    /* -MF */
    const char *dep_target;  /* -MT/-MQ */
    const char *force_include; /* -include */
} Options;

static void dep_quote(Buf *b, const char *s)
{
    for (; *s; s++) {
        if (*s == ' ' || *s == '\t' || *s == '#')
            buf_byte(b, '\\');
        else if (*s == '$')
            buf_byte(b, '$');
        buf_byte(b, *s);
    }
}

static void write_deps(const char *src, Options *opt)
{
    Buf b;
    char *target;
    FILE *f = stdout;
    int i;

    if (opt->dep_target != NULL) {
        target = xstrdup(opt->dep_target);
    } else {
        const char *slash = strrchr(src, '/');
        const char *nm = (slash != NULL) ? slash + 1 : src;
        const char *dot = strrchr(nm, '.');
        size_t len = (dot != NULL) ? (size_t)(dot - nm) : strlen(nm);
        char base[4096];
        snprintf(base, sizeof(base), "%.*s.o", (int)len, nm);
        target = xstrdup(base);
    }
    buf_init(&b);
    dep_quote(&b, target);
    buf_puts(&b, ":");
    for (i = 0; i < g_dep_n; i++) {
        buf_puts(&b, i == 0 ? " " : " \\\n ");
        dep_quote(&b, g_dep_files[i]);
    }
    buf_byte(&b, '\n');
    if (opt->dep_phony) {
        for (i = 1; i < g_dep_n; i++) {
            buf_puts(&b, "\n");
            dep_quote(&b, g_dep_files[i]);
            buf_puts(&b, ":\n");
        }
    }
    if (opt->dep_file != NULL) {
        f = fopen(opt->dep_file, "wb");
        if (f == NULL)
            error("cannot open %s", opt->dep_file);
    }
    if (b.len > 0)
        fwrite(b.p, 1, b.len, f);
    if (f != stdout)
        fclose(f);
    free(b.p);
    free(target);
}

/* 编译入口（核心流水线）：
 *   读源文件 -> 预处理（含宏/包含/依赖收集）-> 词法 -> 解析 -> 代码生成；
 *   可选输出 -E 预处理文本、-M 依赖，或 -g 时追加 DWARF。
 * 返回 malloc 的汇编文本；仅预处理/依赖模式下返回 NULL。 */
static char *compile_to_asm(const char *path, Options *opt)
{
    char *src = read_file(path);
    Buf pp;
    Buf asmbuf;
    IncludePath inc;
    int i;
    Token *tokens;
    Function *fn;

    XLOG("cc1: input=%s", path);

    buf_init(&pp);
    inc.dirs = opt->include_dirs;
    inc.ndirs = opt->n_include;
    inc.sysdirs = opt->sysdirs;
    inc.nsysdirs = opt->n_sysdirs;
    g_dep_exclude_system = (opt->dep_mode == 2 || opt->dep_mode == 4);
    g_dep_n = 0;
    dep_add(path);          /* 主源文件始终在依赖列表首位 */
    macro_define("__STDC__", "1");
    macro_define("__STDC_HOSTED__", "1");
    macro_define("__STDC_VERSION__", "201710L");
    macro_define("__STDC_NO_VLA__", "1");
    macro_define("__STDC_NO_ATOMICS__", "1");
    macro_define("__STDC_NO_COMPLEX__", "1");
    macro_define("__STDC_NO_THREADS__", "1");
    macro_define("__xarch__", "1");
    macro_define("__LP64__", "1");
    macro_define("__CHAR_UNSIGNED__", "1");
    for (i = 0; i < opt->n_defines; i++) {
        char *d = opt->defines[i];
        char *eq = strchr(d, '=');
        if (eq) {
            char *name = xstrndup(d, (size_t)(eq - d));
            macro_define(name, eq + 1);
            free(name);
        } else {
            macro_define(d, "1");
        }
    }
    for (i = 0; i < opt->n_undefs; i++)
        macro_undef(opt->undefs[i]);
    if (opt->force_include != NULL) {
        char *fi = find_include(opt->force_include, NULL, 0, &inc);
        char *sub;
        if (fi == NULL) {
            if (access(opt->force_include, R_OK) != 0)
                error("include not found: %s", opt->force_include);
            fi = xstrdup(opt->force_include);
        }
        sub = read_file(fi);
        pp_file(fi, sub, &inc, &pp, 0);
        free(sub);
        free(fi);
    }
    pp_file(path, src, &inc, &pp, 0);
    XLOG("cc1: preprocessed=%zu bytes", pp.len);
    XLOG("cc1: deps=%d", g_dep_n);

    if (opt->dep_mode != 0)
        write_deps(path, opt);
    if (opt->dep_mode == 1 || opt->dep_mode == 2) {
        /* -M/-MM：只输出依赖，不做编译 */
        free(pp.p);
        free(src);
        return NULL;
    }

    if (opt->preprocess_only) {
        printf("%s", pp.p ? pp.p : "");
        free(pp.p);
        free(src);
        XLOG("cc1: preprocess-only output=%zu bytes", pp.len);
        return NULL;
    }

    g_src_line = 1;
    tokens = tokenize(pp.p);
    g_tok = tokens;
    g_locals = NULL;
    g_globals = NULL;
    g_funcs = NULL;
    g_typedefs = NULL;
    g_scope = 1;
    g_local_off = 0;
    g_strlits = NULL;
    g_str_id = 0;
    g_tags = NULL;
    g_enum_consts = NULL;
    dbg_lines_reset();
    g_dbg_lines_on = opt->debug;
    parse_program();

    {
        Function *f;
        Var *v;
        int nf = 0, ng = 0;
        for (f = g_funcs; f; f = f->next)
            nf++;
        for (v = g_globals; v; v = v->next)
            ng++;
        XLOG("cc1: functions=%d globals=%d", nf, ng);
    }

    for (fn = g_funcs; fn; fn = fn->next)
        collect_strings(fn->body);

    buf_init(&asmbuf);
    {
        char *membuf = NULL;
        size_t memlen = 0;
        FILE *out = open_memstream(&membuf, &memlen);
        if (out == NULL)
            error("open_memstream failed");
        g_out = out;
        if (opt->factor != NULL) {
            if (strcmp(opt->factor, "none") == 0) {
                g_emit_factor = "0";
            } else {
                char *end;
                long val = strtol(opt->factor, &end, 0);
                if (opt->factor[0] == '\0' || *end != '\0' ||
                    val < 0 || val > 0xFFFF || val == 0x0001)
                    error("invalid -mfactor value: %s (expected 0x0..0xffff or none)", opt->factor);
                g_emit_factor = opt->factor;
            }
        } else {
            g_emit_factor = "0x0012";
        }
        emit("\t.text\n");
        if (opt->debug)
            emit(".L.dbg.text_start:\n");
        for (fn = g_funcs; fn; fn = fn->next)
            gen_function(fn);
        if (opt->debug)
            emit(".L.dbg.text_end:\n");
        gen_globals();
        gen_strings();
        gen_attrs();
        if (opt->debug)
            gen_dwarf(path);
        fclose(out);
        asmbuf.p = membuf;
        asmbuf.len = memlen;
        asmbuf.cap = memlen + 1;
    }
    free(pp.p);
    free(src);
    XLOG("cc1: asm=%zu bytes", asmbuf.len);
    return asmbuf.p;
}

/* ---------------- cc1 / 驱动 ---------------- */

static void cc1_usage(const char *prog)
{
    printf("usage: %s [-E] [-S] [-o OUT] [-I DIR] [-D NAME[=VAL]] [-U NAME] "
           "[-mfactor=0xN] [-include FILE] [-isystem DIR] "
           "[-M|-MM|-MD|-MMD [-MF FILE] [-MT TARGET] [-MP]] "
           "[--log FILE] INPUT.c\n", prog);
}

/* cc1 主程序：解析 -E/-S/-o/-I/-D/-U/-isystem/-M* 等选项，
 * 调用 compile_to_asm，并把结果写到标准输出或 -o 指定文件。 */
int main(int argc, char **argv)
{
    Options opt;
    const char *outpath = NULL;
    const char *inpath = NULL;
    const char *logpath = NULL;
    int do_E = 0;
    int i;

    memset(&opt, 0, sizeof(opt));
    init_types();
    opt.include_dirs = xmalloc(sizeof(char *) * ((size_t)argc + 4));
    opt.sysdirs = xmalloc(sizeof(char *) * ((size_t)argc + 4));
    opt.defines = xmalloc(sizeof(char *) * ((size_t)argc + 4));
    opt.undefs = xmalloc(sizeof(char *) * ((size_t)argc + 4));

    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "-E") == 0) { do_E = 1; continue; }
        if (strcmp(a, "-S") == 0 || strcmp(a, "-quiet") == 0) continue;
        if (strcmp(a, "--log") == 0 && i + 1 < argc) { logpath = argv[++i]; continue; }
        if (strcmp(a, "-o") == 0 && i + 1 < argc) { outpath = argv[++i]; continue; }
        if (strcmp(a, "-I") == 0 && i + 1 < argc) { opt.include_dirs[opt.n_include++] = argv[++i]; continue; }
        if (strncmp(a, "-I", 2) == 0) { opt.include_dirs[opt.n_include++] = (char *)(a + 2); continue; }
        if (strcmp(a, "-isystem") == 0 && i + 1 < argc) { opt.sysdirs[opt.n_sysdirs++] = argv[++i]; continue; }
        if (strncmp(a, "-isystem", 8) == 0) { opt.sysdirs[opt.n_sysdirs++] = (char *)(a + 8); continue; }
        if (strcmp(a, "-D") == 0 && i + 1 < argc) { opt.defines[opt.n_defines++] = argv[++i]; continue; }
        if (strncmp(a, "-D", 2) == 0) { opt.defines[opt.n_defines++] = (char *)(a + 2); continue; }
        if (strcmp(a, "-U") == 0 && i + 1 < argc) { opt.undefs[opt.n_undefs++] = argv[++i]; continue; }
        if (strncmp(a, "-U", 2) == 0) { opt.undefs[opt.n_undefs++] = (char *)(a + 2); continue; }
        if (strcmp(a, "-M") == 0) { opt.dep_mode = 1; continue; }
        if (strcmp(a, "-MM") == 0) { opt.dep_mode = 2; continue; }
        if (strcmp(a, "-MD") == 0) { if (opt.dep_mode < 3) opt.dep_mode = 3; continue; }
        if (strcmp(a, "-MMD") == 0) { if (opt.dep_mode < 4) opt.dep_mode = 4; continue; }
        if (strcmp(a, "-MF") == 0 && i + 1 < argc) { opt.dep_file = argv[++i]; continue; }
        if (strncmp(a, "-MF", 3) == 0) { opt.dep_file = a + 3; continue; }
        if (strcmp(a, "-MT") == 0 && i + 1 < argc) { opt.dep_target = argv[++i]; continue; }
        if (strcmp(a, "-MQ") == 0 && i + 1 < argc) { opt.dep_target = argv[++i]; continue; }
        if (strcmp(a, "-MP") == 0) { opt.dep_phony = 1; continue; }
        if (strcmp(a, "-include") == 0 && i + 1 < argc) { opt.force_include = argv[++i]; continue; }
        if (strncmp(a, "-mfactor=", 9) == 0) { opt.factor = a + 9; continue; }
        if (strcmp(a, "-g") == 0 || strcmp(a, "-gdwarf-5") == 0) { opt.debug = 1; continue; }
        if (strcmp(a, "-std=c17") == 0 || strcmp(a, "-std=gnu17") == 0 ||
            strcmp(a, "-std=c11") == 0 || strncmp(a, "-O", 2) == 0 ||
            strcmp(a, "-Wall") == 0 ||
            strcmp(a, "-Wextra") == 0 || strcmp(a, "-Werror") == 0 ||
            strcmp(a, "-pedantic") == 0)
            continue;
        if (strcmp(a, "--version") == 0 || strcmp(a, "-v") == 0) {
            printf("xarch-cc1 (xarch-toolchain) %s (C17)\n", XARCH_FULL_VERSION);
            return 0;
        }
        if (strcmp(a, "-dumpmachine") == 0) { printf("xarch-linux-gnu\n"); return 0; }
        if (strcmp(a, "--help") == 0 || strcmp(a, "-h") == 0) { cc1_usage(argv[0]); return 0; }
        if (a[0] == '-') {
            fprintf(stderr, "xarch-cc1: unknown option: %s\n", a);
            return 1;
        }
        if (inpath != NULL)
            error("multiple input files are not supported");
        inpath = a;
    }
    if (inpath == NULL) {
        cc1_usage(argv[0]);
        return 1;
    }

    /* -M/-MM 时 -o 指定依赖输出文件（与 GCC 一致） */
    if ((opt.dep_mode == 1 || opt.dep_mode == 2) &&
        opt.dep_file == NULL && outpath != NULL)
        opt.dep_file = outpath;
    /* -MD/-MMD 未给出 -MF 时，按输出/输入名推导 .d */
    if ((opt.dep_mode == 3 || opt.dep_mode == 4) && opt.dep_file == NULL) {
        static char deffile[4096];
        const char *b = (outpath != NULL) ? outpath : inpath;
        const char *slash = strrchr(b, '/');
        const char *nm = (slash != NULL) ? slash + 1 : b;
        const char *dot = strrchr(nm, '.');
        size_t blen = (size_t)(nm - b);
        size_t nlen = (dot != NULL) ? (size_t)(dot - nm) : strlen(nm);
        if (blen + nlen + 3 >= sizeof(deffile))
            error("dependency filename too long");
        memcpy(deffile, b, blen + nlen);
        memcpy(deffile + blen + nlen, ".d", 3);
        opt.dep_file = deffile;
    }

    xlog_open(logpath);
    atexit(xlog_close);
    XLOG("cc1: output=%s mode=%s", outpath ? outpath : "<stdout>",
         do_E ? "E" : "S");

    opt.preprocess_only = do_E;
    if (do_E) {
        if (outpath != NULL && freopen(outpath, "w", stdout) == NULL)
            error("cannot open %s", outpath);
        (void)compile_to_asm(inpath, &opt);
        return 0;
    }
    {
        char *asmtxt = compile_to_asm(inpath, &opt);
        FILE *f = (outpath != NULL) ? fopen(outpath, "wb") : stdout;
        if (f == NULL)
            error("cannot open %s", outpath ? outpath : "<stdout>");
        if (asmtxt != NULL)
            fwrite(asmtxt, 1, strlen(asmtxt), f);
        if (outpath != NULL)
            fclose(f);
        free(asmtxt);
    }
    return 0;
}
