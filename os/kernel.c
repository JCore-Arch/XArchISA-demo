/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * xarch-os 最小内核（M 模式）
 *
 * 运行环境：xarch-fsim 全系统模拟器；无 libc、无 MMU、单 hart。
 *
 * 组成：
 *   - UART 轮询控制台（0x10000000）+ 行编辑；
 *   - ramfs：12 个固定槽位的内存文件系统；
 *   - M 模式定时器中断（mtime/mtimecmp）与 trap 分发；
 *   - 协作式 U 模式任务与定时器抢占式调度演示；
 *   - PMP entry0（NAPOT）U 模式隔离演示；
 *   - OSLOG MMIO（0x10003000）结构化日志；
 *   - shutdown 端口（0x10002000）。
 *
 * 控制台命令：help/echo/ls/cat/write/rm/fsstat/user/preempt/pmp/
 *             tick/uptime/clear/ver/halt。
 *
 * 限制：单 hart、无 MMU、U 模式共享同一地址空间；PMP 仅 entry0；
 * ramfs 不持久化；抢占为固定时间片、无优先级。
 */
#include <stdint.h>
#include <stdarg.h>

#define UART_BASE   0x10000000UL
#define TIMER_BASE  0x10001000UL
#define SHUTDOWN    0x10002000UL
#define OSLOG       0x10003000UL

#define REG8(a)   (*(volatile unsigned char *)(a))
#define REG64(a)  (*(volatile unsigned long *)(a))

#define LINE_MAX 128

extern void trap_install(void *fn);
extern void irq_enable(void);
extern void csr_set_mepc(unsigned long pc);
extern void trap_entry(void);
extern unsigned long irq_save(void);
extern void irq_restore(unsigned long flags);

static void klogf(const char *tag, const char *fmt, ...);
static void klog_str(const char *tag, const char *msg);

static volatile int g_ticks;
static volatile int g_timer_delta = 512;
static int g_preempt;
static int g_pmp_demo;
static unsigned long g_preempt_count;
static unsigned long g_spin_a;
static unsigned long g_spin_b;
static char g_line[LINE_MAX];
static int g_len;

/* UART 轮询输出：直接写 THR；不检查 LSR，模拟器/16550 会立即接收。 */
static void uart_putc(char c)
{
    REG8(UART_BASE) = (unsigned char)c;
}

static void uart_puts(const char *s)
{
    while (*s != '\0')
        uart_putc(*s++);
}

/* 最小字符串/内存工具：内核不链接 libc，因此自带有界版本。 */
static int kstrcmp(const char *a, const char *b)
{
    while (*a != '\0' && *a == *b) {
        a++;
        b++;
    }
    return (int)(unsigned char)*a - (int)(unsigned char)*b;
}

static int kstrlen(const char *s)
{
    int n = 0;
    while (s[n] != '\0')
        n++;
    return n;
}

static void kstrcpy(char *d, const char *s, int cap)
{
    int i = 0;
    while (i + 1 < cap && s[i] != '\0') {
        d[i] = s[i];
        i++;
    }
    d[i] = '\0';
}

/* ---------------- 内存文件系统（ramfs） ----------------
 * 固定 12 个槽位、文件名 24 字节、内容 192 字节；无目录层级、不持久化。
 * 所有操作都是线性扫描；写入超过 FS_DATA_MAX-1 时截断。
 */

#define FS_MAX_FILES 12
#define FS_NAME_MAX  24
#define FS_DATA_MAX  192

typedef struct {
    int used;
    char name[FS_NAME_MAX];
    int size;
    char data[FS_DATA_MAX];
} FsFile;

static FsFile g_fs[FS_MAX_FILES];

/* 按名字查找文件；未找到返回 0。 */
static FsFile *fs_find(const char *name)
{
    int i;
    char key[FS_NAME_MAX];
    kstrcpy(key, name, FS_NAME_MAX);
    for (i = 0; i < FS_MAX_FILES; i++)
        if (g_fs[i].used && kstrcmp(g_fs[i].name, key) == 0)
            return &g_fs[i];
    return 0;
}

/* 创建或复用文件；槽位耗尽返回 0。 */
static FsFile *fs_create(const char *name)
{
    FsFile *f = fs_find(name);
    int i;
    if (f != 0)
        return f;
    for (i = 0; i < FS_MAX_FILES; i++) {
        if (!g_fs[i].used) {
            g_fs[i].used = 1;
            kstrcpy(g_fs[i].name, name, FS_NAME_MAX);
            g_fs[i].size = 0;
            g_fs[i].data[0] = '\0';
            klogf("FS", "create %s", name);
            return &g_fs[i];
        }
    }
    return 0;
}

/* 写入文件：创建/覆盖，内容截断到 FS_DATA_MAX-1 并补 NUL。
 * 返回实际写入字节数，失败返回 -1。 */
static int fs_write(const char *name, const char *text)
{
    FsFile *f = fs_create(name);
    int n;
    if (f == 0)
        return -1;
    n = kstrlen(text);
    if (n > FS_DATA_MAX - 1)
        n = FS_DATA_MAX - 1;
    {
        int i;
        for (i = 0; i < n; i++)
            f->data[i] = text[i];
        f->data[n] = '\0';
    }
    f->size = n;
    klogf("FS", "write %s size=%d", name, n);
    return n;
}

/* 读取文件到 buf（最多 cap-1 字节并补 NUL）；返回字节数，失败返回 -1。 */
static int fs_read(const char *name, char *buf, int cap)
{
    FsFile *f;
    int n;
    if (buf == 0 || cap <= 0)
        return -1;
    f = fs_find(name);
    if (f == 0)
        return -1;
    n = f->size;
    if (n > cap - 1)
        n = cap - 1;
    {
        int i;
        for (i = 0; i < n; i++)
            buf[i] = f->data[i];
        buf[n] = '\0';
    }
    klogf("FS", "read %s size=%d", name, n);
    return n;
}

/* 删除文件：只清 used/size，槽位可被后续 create 复用。 */
static int fs_remove(const char *name)
{
    FsFile *f = fs_find(name);
    if (f == 0)
        return -1;
    f->used = 0;
    f->size = 0;
    klogf("FS", "remove %s", name);
    return 0;
}

static void fs_list(void)
{
    int i, n = 0;
    for (i = 0; i < FS_MAX_FILES; i++) {
        if (g_fs[i].used) {
            kprintf("  %s (%d bytes)\n", g_fs[i].name, g_fs[i].size);
            n++;
        }
    }
    if (n == 0)
        uart_puts("  (empty)\n");
}

static void fs_stat(void)
{
    int i, n = 0, bytes = 0;
    for (i = 0; i < FS_MAX_FILES; i++) {
        if (g_fs[i].used) {
            n++;
            bytes += g_fs[i].size;
        }
    }
    kprintf("files=%d/%d bytes=%d\n", n, FS_MAX_FILES, bytes);
}

/* ---------------- 格式化输出与日志 ----------------
 * 不依赖 libc：用一个 PutcFn 抽象同时支持 UART 与 OSLOG。
 * vformat 支持 %s/%c/%d/%u/%x/%p/%%；不支持宽度/精度/浮点。
 * klogf 在写 OSLOG 前用 irq_save/irq_restore 保护，避免日志被定时器中断打断。
 */
typedef void (*PutcFn)(char);

static void puts_to(PutcFn out, const char *s)
{
    while (*s != '\0')
        out(*s++);
}

static void print_hex_to(PutcFn out, uint64_t v)
{
    char buf[20];
    int n = 0;
    if (v == 0) {
        out('0');
        return;
    }
    while (v != 0 && n < 16) {
        unsigned d = (unsigned)(v & 0xF);
        buf[n++] = (char)(d < 10 ? '0' + d : 'a' + d - 10);
        v >>= 4;
    }
    while (n > 0)
        out(buf[--n]);
}

static void print_dec_to(PutcFn out, long v)
{
    char buf[24];
    int n = 0;
    unsigned long u;
    if (v < 0) {
        out('-');
        u = (unsigned long)(-v);
    } else {
        u = (unsigned long)v;
    }
    if (u == 0) {
        out('0');
        return;
    }
    while (u != 0 && n < 20) {
        buf[n++] = (char)('0' + (u % 10));
        u /= 10;
    }
    while (n > 0)
        out(buf[--n]);
}

/* 最小 printf 引擎：解析 %s/%c/%d/%u/%x/%p/%%，
 * 通过 PutcFn 输出到 UART 或 OSLOG；未知转换原样输出。 */
static void vformat(PutcFn out, const char *fmt, va_list ap)
{
    while (*fmt != '\0') {
        if (*fmt != '%') {
            out(*fmt++);
            continue;
        }
        fmt++;
        if (*fmt == 's') {
            puts_to(out, va_arg(ap, const char *));
        } else if (*fmt == 'c') {
            out((char)va_arg(ap, int));
        } else if (*fmt == 'd') {
            print_dec_to(out, va_arg(ap, int));
        } else if (*fmt == 'u') {
            print_dec_to(out, (long)(unsigned)va_arg(ap, unsigned));
        } else if (*fmt == 'x') {
            print_hex_to(out, (uint64_t)(unsigned)va_arg(ap, unsigned));
        } else if (*fmt == 'p') {
            puts_to(out, "0x");
            print_hex_to(out, (uint64_t)va_arg(ap, unsigned long));
        } else if (*fmt == '%') {
            out('%');
        } else {
            out('%');
            out(*fmt);
        }
        if (*fmt != '\0')
            fmt++;
    }
}

static void kprintf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vformat(uart_putc, fmt, ap);
    va_end(ap);
}

/* 内核日志：输出到全系统模拟器的 OSLOG MMIO（0x10003000）。 */
static void log_putc(char c)
{
    REG8(OSLOG) = (unsigned char)c;
}

/* 结构化日志：[TAG] message\n 写入 OSLOG MMIO。
 * 用 irq_save/irq_restore 保证一条日志不被定时器中断插入。 */
static void klogf(const char *tag, const char *fmt, ...)
{
    va_list ap;
    unsigned long flags = irq_save();
    log_putc('[');
    puts_to(log_putc, tag);
    puts_to(log_putc, "] ");
    va_start(ap, fmt);
    vformat(log_putc, fmt, ap);
    va_end(ap);
    log_putc('\n');
    irq_restore(flags);
}

static void klog_str(const char *tag, const char *msg)
{
    klogf(tag, "%s", msg);
}

/* 设置下一次定时器中断：mtimecmp = mtime + delta。 */
static void timer_set(uint64_t delta)
{
    unsigned long now = REG64(TIMER_BASE);
    REG64(TIMER_BASE + 8) = now + delta;
}

/* M 模式 trap 分发（trap.s 保存 caller-saved 后调用）：
 *   - 定时器中断：tick++ 并重装 mtimecmp；
 *   - ecall (cause=11)：M 模式演示用，跳过 6 字节指令长度；
 *   - 其他：panic 并通过 shutdown 端口停机。 */
void trap_handler(unsigned long cause, unsigned long epc)
{
    if (cause == 0x8000000000000007UL) {
        g_ticks++;
        if ((g_ticks & 31) == 0)
            klogf("TIMER", "tick=%d", g_ticks);
        timer_set((uint64_t)g_timer_delta);
        return;
    }
    if (cause == 11) {
        kprintf("\n[ecall] from %p\n", epc);
        csr_set_mepc(epc + 6);
        return;
    }
    kprintf("\n[panic] trap cause=%p epc=%p\n", cause, epc);
    klogf("PANIC", "M trap cause=%p epc=%p", cause, epc);
    REG64(SHUTDOWN) = 0xdead;
}

/* ---------------- 用户态任务与调度器 ---------------- */

typedef struct {
    uint64_t ra;        /*   0 */
    uint64_t a[8];      /*   8..71   a0-a7 */
    uint64_t t[7];      /*  72..127  t0-t6 */
    uint64_t s[12];     /* 128..223  s0-s11 */
    uint64_t sp;        /* 224 */
    uint64_t pc;        /* 232 */
} TrapFrame;

#define TASK_READY 0
#define TASK_RUN    1
#define TASK_DONE   2

typedef struct {
    int pid;
    int state;
    TrapFrame tf;
} Task;

extern void enter_task(TrapFrame *tf, int irq);
extern void trap_entry_user(void);
extern void csr_set_mpp_m(void);
extern unsigned long csr_mtval(void);
extern void pmp_init(void);
extern unsigned long stack_top;
static void console_loop(void);

extern int sys_write(const char *s);
extern int sys_fs_write(const char *name, const char *text);
extern int sys_fs_read(const char *name, char *buf, int cap);
extern int sys_yield(void);
extern int sys_exit(int code);
extern int sys_getpid(void);

static Task g_tasks[2];
static int g_cur = -1;
static TrapFrame g_mret_frame;
static unsigned char g_ustack_a[4096];
static unsigned char g_ustack_b[4096];
static char g_user_buf[64];
unsigned long kernel_trap_sp;
static unsigned char g_kernel_trap_stack[8192];

static void frame_copy(TrapFrame *d, const TrapFrame *s)
{
    uint64_t *dp = (uint64_t *)d;
    const uint64_t *sp = (const uint64_t *)s;
    unsigned i;
    for (i = 0; i < sizeof(TrapFrame) / sizeof(uint64_t); i++)
        dp[i] = sp[i];
}

/* 初始化一个用户任务的 TrapFrame：
 *   - 入口地址放到 pc；
 *   - sp 指到用户栈顶（16 字节对齐）；
 *   - MPP 设为 U 模式（0），mstatus 的 MIE/MPIE 由 enter_task 设置。 */
static void frame_init(TrapFrame *tf, void (*entry)(void), unsigned char *stack,
                       unsigned stack_size, int pid)
{
    unsigned i;
    uint64_t *p = (uint64_t *)tf;
    for (i = 0; i < sizeof(TrapFrame) / sizeof(uint64_t); i++)
        p[i] = 0;
    tf->pc = (uint64_t)entry;
    tf->sp = ((uint64_t)stack + stack_size) & ~15ull;
    tf->a[0] = (uint64_t)pid;
}

/* 轮转选择下一个 READY 任务；从 g_cur 的下一个开始，找不到返回 -1。
 * 两个任务时等价于简单的 round-robin。 */
static int sched_pick(void)
{
    int i;
    for (i = 1; i <= 2; i++) {
        int idx = (g_cur + i + 2) % 2;
        if (g_tasks[idx].state == TASK_READY) {
            g_tasks[idx].state = TASK_RUN;
            g_cur = idx;
            return idx;
        }
    }
    return -1;
}

static void user_a(void)
{
    sys_write("userA: start\n");
    sys_fs_write("u.txt", "written by user A");
    sys_yield();
    sys_write("userA: resumed\n");
    sys_exit(0);
}

static void user_b(void)
{
    int n;
    sys_write("userB: start\n");
    n = sys_fs_read("u.txt", g_user_buf, sizeof(g_user_buf));
    if (n >= 0) {
        sys_write("userB: read u.txt = ");
        sys_write(g_user_buf);
        sys_write("\n");
    } else {
        sys_write("userB: u.txt missing\n");
    }
    sys_yield();
    sys_write("userB: resumed\n");
    sys_exit(0);
}

static void user_demo_finish(void)
{
    trap_install((void *)trap_entry);
    timer_set(512);
    irq_enable();
    klog_str("SCHED", "all user tasks exited");
    uart_puts("\n[sched] all user tasks exited\n");
    console_loop();
}

static void preempt_a(void)
{
    unsigned long i;
    sys_write("preemptA: start\n");
    for (i = 0; i < 40000; i++)
        g_spin_a = i;
    sys_write("preemptA: done\n");
    sys_exit(0);
}

static void preempt_b(void)
{
    unsigned long i;
    sys_write("preemptB: start\n");
    for (i = 0; i < 50000; i++)
        g_spin_b = i;
    sys_write("preemptB: done\n");
    sys_exit(0);
}

static void preempt_demo_finish(void)
{
    g_preempt = 0;
    g_timer_delta = 512;
    trap_install((void *)trap_entry);
    timer_set(512);
    irq_enable();
    klog_str("SCHED", "all preemptive tasks exited");
    uart_puts("\n[sched] all preemptive tasks exited\n");
    console_loop();
}

static void pmp_bad(void)
{
    sys_write("pmp: trying U-mode MMIO...\n");
    REG64(UART_BASE) = 0x21;          /* PMP 应拦截 */
    sys_write("pmp: NOT trapped\n");
    sys_exit(0);
}

static void pmp_demo_finish(void)
{
    g_pmp_demo = 0;
    trap_install((void *)trap_entry);
    timer_set(512);
    irq_enable();
    klog_str("SCHED", "pmp demo finished");
    uart_puts("\n[pmp] demo finished\n");
    console_loop();
}

/* 构造“返回 M 模式后继续跑演示收尾函数”的 TrapFrame。
 * 根据当前演示类型选择收尾函数，并把 sp 切回内核栈、MPP 设为 M。 */
static TrapFrame *sched_finish(void)
{
    unsigned i;
    uint64_t *p = (uint64_t *)&g_mret_frame;
    for (i = 0; i < sizeof(TrapFrame) / sizeof(uint64_t); i++)
        p[i] = 0;
    if (g_pmp_demo)
        g_mret_frame.pc = (uint64_t)pmp_demo_finish;
    else if (g_preempt)
        g_mret_frame.pc = (uint64_t)preempt_demo_finish;
    else
        g_mret_frame.pc = (uint64_t)user_demo_finish;
    g_mret_frame.sp = (uint64_t)&stack_top & ~15ull;
    csr_set_mpp_m();
    return &g_mret_frame;
}

static int user_buf_ok(unsigned long addr, unsigned long len)
{
    unsigned long lo = 0x1000;
    unsigned long hi = 0x04000000;
    if (addr < lo || addr >= hi)
        return 0;
    if (len > hi - addr)
        return 0;
    return 1;
}

static int user_str_ok(unsigned long addr, unsigned long max_len)
{
    unsigned long lo = 0x1000;
    unsigned long hi = 0x04000000;
    unsigned long i = 0;
    const char *s;
    if (addr < lo || addr >= hi)
        return 0;
    s = (const char *)addr;
    while (i < max_len && addr + i < hi) {
        if (s[i] == '\0')
            return 1;
        i++;
    }
    return 0;
}

/* U 模式 trap 分发（trap_entry_user 保存完整 TrapFrame 后调用）：
 *   - 定时器中断：抢占模式下保存当前任务、选择下一个、重装定时器；
 *   - ecall (cause=8)：分派 write/yield/fs 系列 syscall/exit/getpid；
 *   - load/store access fault：标记任务结束并调度下一个；
 *   - 其他：panic。
 * 返回值是继续执行的 TrapFrame 指针。 */
TrapFrame *user_trap(TrapFrame *tf)
{
    unsigned long cause = csr_mcause();
    unsigned long num;

    if (cause == 0x8000000000000007UL) {   /* U 模式定时器中断 */
        g_ticks++;
        if (!g_preempt) {                  /* 协作模式不应到达 */
            timer_set((uint64_t)g_timer_delta);
            return tf;
        }
        frame_copy(&g_tasks[g_cur].tf, tf);
        g_tasks[g_cur].state = TASK_READY;
        {
            int old = g_tasks[g_cur].pid;
            int next = sched_pick();
            g_preempt_count++;
            if (next < 0) {
                timer_set((uint64_t)g_timer_delta);
                return sched_finish();
            }
            klogf("SCHED", "preempt pid %d -> %d (#%d)", old,
                  g_tasks[next].pid, (int)g_preempt_count);
            /* 必须在日志/切换之后重装定时器：M 模式处理本身也消耗仿真步数，
             * 若提前设置，返回 U 模式时可能已经再次到期，导致任务无法推进。 */
            timer_set((uint64_t)g_timer_delta);
            return &g_tasks[next].tf;
        }
    }

    if (cause == 5 || cause == 7) {   /* U 模式 load/store access fault */
        unsigned long addr = csr_mtval();
        int pid = g_tasks[g_cur].pid;
        klogf("SCHED", "pid=%d access fault cause=%d addr=0x%x",
              pid, (int)cause, (unsigned)addr);
        kprintf("\n[pmp] U-mode access denied: pid=%d cause=%d addr=0x%x\n",
                pid, (int)cause, (unsigned)addr);
        g_tasks[g_cur].state = TASK_DONE;
        {
            int next = sched_pick();
            if (next < 0)
                return sched_finish();
            return &g_tasks[next].tf;
        }
    }

    if (cause == 8) {                 /* U-mode ecall */
        num = tf->a[7];
        if (num == 1) {               /* write string */
            const char *s = (const char *)tf->a[0];
            int n;
            if (!user_str_ok(tf->a[0], 4096)) {
                tf->a[0] = (uint64_t)-1;
                tf->pc += 6;
                return tf;
            }
            n = kstrlen(s);
            klogf("SYS", "pid=%d write len=%d", g_tasks[g_cur].pid, n);
            uart_puts(s);
            tf->a[0] = (uint64_t)n;
            tf->pc += 6;
            return tf;
        }
        if (num == 3) {               /* fs_write(name, text) */
            if (!user_str_ok(tf->a[0], 4096) || !user_str_ok(tf->a[1], 4096)) {
                tf->a[0] = (uint64_t)-1;
                tf->pc += 6;
                return tf;
            }
            klogf("SYS", "pid=%d fs_write \"%s\"",
                  g_tasks[g_cur].pid, (const char *)tf->a[0]);
            tf->a[0] = (uint64_t)fs_write((const char *)tf->a[0],
                                          (const char *)tf->a[1]);
            tf->pc += 6;
            return tf;
        }
        if (num == 4) {               /* fs_read(name, buf, cap) */
            int cap = (int)tf->a[2];
            if (cap <= 0 || !user_str_ok(tf->a[0], 4096) ||
                !user_buf_ok(tf->a[1], (unsigned long)cap)) {
                tf->a[0] = (uint64_t)-1;
                tf->pc += 6;
                return tf;
            }
            klogf("SYS", "pid=%d fs_read \"%s\"",
                  g_tasks[g_cur].pid, (const char *)tf->a[0]);
            tf->a[0] = (uint64_t)fs_read((const char *)tf->a[0],
                                         (char *)tf->a[1], cap);
            tf->pc += 6;
            return tf;
        }
        if (num == 6) {               /* getpid */
            tf->a[0] = (uint64_t)g_tasks[g_cur].pid;
            tf->pc += 6;
            return tf;
        }
        if (num == 2 || num == 5) {   /* yield / exit */
            tf->pc += 6;
            if (num == 5) {
                klogf("SCHED", "pid=%d exit", g_tasks[g_cur].pid);
                g_tasks[g_cur].state = TASK_DONE;
            } else {
                klogf("SCHED", "pid=%d yield", g_tasks[g_cur].pid);
                frame_copy(&g_tasks[g_cur].tf, tf);
                g_tasks[g_cur].state = TASK_READY;
            }
            {
                int old = g_tasks[g_cur].pid;
                int next = sched_pick();
                if (next < 0)
                    return sched_finish();
                klogf("SCHED", "pid %d -> %d", old, g_tasks[next].pid);
                return &g_tasks[next].tf;
            }
        }
        tf->a[0] = (uint64_t)-1;
        tf->pc += 6;
        return tf;
    }

    /* 其余异常视为 panic */
    kprintf("\n[user panic] cause=%p pc=%p\n", (uint64_t)cause, tf->pc);
    klogf("PANIC", "U trap cause=%p pc=%p", (uint64_t)cause, tf->pc);
    REG64(SHUTDOWN) = 0xdead;
    return tf;
}

static void run_user_demo(void)
{
    int next;
    frame_init(&g_tasks[0].tf, user_a, g_ustack_a, sizeof(g_ustack_a), 1);
    frame_init(&g_tasks[1].tf, user_b, g_ustack_b, sizeof(g_ustack_b), 2);
    g_tasks[0].pid = 1;
    g_tasks[1].pid = 2;
    g_tasks[0].state = TASK_READY;
    g_tasks[1].state = TASK_READY;
    g_cur = -1;
    next = sched_pick();
    kernel_trap_sp = ((unsigned long)g_kernel_trap_stack +
                      sizeof(g_kernel_trap_stack)) & ~15ull;
    uart_puts("[sched] starting user tasks (cooperative)\n");
    klogf("SCHED", "start tasks=2");
    (void)irq_save();
    trap_install((void *)trap_entry_user);
    enter_task(&g_tasks[next].tf, 0);
}

static void run_preempt_demo(void)
{
    int next;
    frame_init(&g_tasks[0].tf, preempt_a, g_ustack_a, sizeof(g_ustack_a), 3);
    frame_init(&g_tasks[1].tf, preempt_b, g_ustack_b, sizeof(g_ustack_b), 4);
    g_tasks[0].pid = 3;
    g_tasks[1].pid = 4;
    g_tasks[0].state = TASK_READY;
    g_tasks[1].state = TASK_READY;
    g_cur = -1;
    next = sched_pick();
    kernel_trap_sp = ((unsigned long)g_kernel_trap_stack +
                      sizeof(g_kernel_trap_stack)) & ~15ull;
    g_preempt = 1;
    g_preempt_count = 0;
    g_timer_delta = 4096;
    uart_puts("[sched] starting preemptive user tasks\n");
    klogf("SCHED", "start preemptive tasks=2 quantum=%d", (int)g_timer_delta);
    (void)irq_save();
    trap_install((void *)trap_entry_user);
    timer_set((uint64_t)g_timer_delta);
    enter_task(&g_tasks[next].tf, 1);
}

static void run_pmp_demo(void)
{
    int next;
    frame_init(&g_tasks[0].tf, pmp_bad, g_ustack_a, sizeof(g_ustack_a), 5);
    g_tasks[0].pid = 5;
    g_tasks[0].state = TASK_READY;
    g_tasks[1].state = TASK_DONE;
    g_cur = -1;
    next = sched_pick();
    kernel_trap_sp = ((unsigned long)g_kernel_trap_stack +
                      sizeof(g_kernel_trap_stack)) & ~15ull;
    g_preempt = 0;
    g_pmp_demo = 1;
    uart_puts("[sched] starting PMP U-mode demo\n");
    klogf("SCHED", "start pmp task pid=5");
    (void)irq_save();
    trap_install((void *)trap_entry_user);
    enter_task(&g_tasks[next].tf, 0);
}


extern void trap_entry(void);

/* ---------------- 控制台 ----------------
 * 轮询 UART：读取 THR/RBR，非 0 字节交给行编辑；回车执行命令。
 * 无中断/无缓冲，字符回显由 UART 自行完成。
 */
static void console_prompt(void)
{
    uart_puts("xarch-os> ");
}

static void console_help(void)
{
    uart_puts("commands:\n");
    uart_puts("  help          show this help\n");
    uart_puts("  echo TEXT     print TEXT\n");
    uart_puts("  ls            list ramfs files\n");
    uart_puts("  cat NAME      show file\n");
    uart_puts("  write NAME T  create/overwrite file\n");
    uart_puts("  rm NAME       remove file\n");
    uart_puts("  fsstat        filesystem stats\n");
    uart_puts("  user          run U-mode scheduler demo\n");
    uart_puts("  preempt       run timer-preemptive U-mode demo\n");
    uart_puts("  pmp           run U-mode PMP isolation demo\n");
    uart_puts("  tick          timer tick count\n");
    uart_puts("  uptime        timer ticks since boot\n");
    uart_puts("  clear         clear screen (ANSI)\n");
    uart_puts("  ver           version\n");
    uart_puts("  halt          power off\n");
}

/* 控制台命令分发：按空格切出命令与参数，逐条比较。
 * 大部分命令直接操作 ramfs/UART；user/preempt/pmp 进入对应调度演示。 */
static void console_execute(char *line)
{
    char *cmd = line;
    char *arg;

    while (*cmd == ' ')
        cmd++;
    if (*cmd == '\0')
        return;
    klogf("CMD", "%s", cmd);

    arg = cmd;
    while (*arg != '\0' && *arg != ' ')
        arg++;
    if (*arg == ' ') {
        *arg = '\0';
        arg++;
        while (*arg == ' ')
            arg++;
    }

    if (kstrcmp(cmd, "help") == 0) {
        console_help();
    } else if (kstrcmp(cmd, "echo") == 0) {
        uart_puts(arg);
        uart_putc('\n');
    } else if (kstrcmp(cmd, "ls") == 0) {
        fs_list();
    } else if (kstrcmp(cmd, "fsstat") == 0) {
        fs_stat();
    } else if (kstrcmp(cmd, "cat") == 0) {
        char buf[FS_DATA_MAX];
        int n;
        if (*arg == '\0') {
            uart_puts("usage: cat NAME\n");
        } else if ((n = fs_read(arg, buf, sizeof(buf))) < 0) {
            uart_puts("no such file: ");
            uart_puts(arg);
            uart_putc('\n');
        } else {
            uart_puts(buf);
            uart_putc('\n');
        }
    } else if (kstrcmp(cmd, "write") == 0) {
        char *name = arg;
        char *text = arg;
        while (*text != '\0' && *text != ' ')
            text++;
        if (*text == ' ') {
            *text = '\0';
            text++;
            while (*text == ' ')
                text++;
        }
        if (*name == '\0' || *text == '\0') {
            uart_puts("usage: write NAME TEXT\n");
        } else {
            int n = fs_write(name, text);
            if (n < 0)
                uart_puts("write failed: filesystem full\n");
            else
                kprintf("wrote %s (%d bytes)\n", name, n);
        }
    } else if (kstrcmp(cmd, "rm") == 0) {
        if (*arg == '\0')
            uart_puts("usage: rm NAME\n");
        else if (fs_remove(arg) != 0)
            uart_puts("no such file\n");
        else
            kprintf("removed %s\n", arg);
    } else if (kstrcmp(cmd, "tick") == 0 ||
               kstrcmp(cmd, "uptime") == 0) {
        kprintf("ticks=%d\n", (int)g_ticks);
    } else if (kstrcmp(cmd, "clear") == 0) {
        uart_puts("\033[2J\033[H");
    } else if (kstrcmp(cmd, "ver") == 0) {
        uart_puts("xarch-os v0.7 (M-mode, U-mode demo)\n");
    } else if (kstrcmp(cmd, "user") == 0) {
        uart_puts("\n[os] entering U-mode scheduler demo\n");
        run_user_demo();
    } else if (kstrcmp(cmd, "preempt") == 0) {
        uart_puts("\n[os] entering preemptive scheduler demo\n");
        run_preempt_demo();
    } else if (kstrcmp(cmd, "pmp") == 0) {
        uart_puts("\n[os] entering PMP isolation demo\n");
        run_pmp_demo();
    } else if (kstrcmp(cmd, "halt") == 0) {
        uart_puts("[os] bye\n");
        REG64(SHUTDOWN) = 0x5555;
    } else {
        uart_puts("unknown command: ");
        uart_puts(cmd);
        uart_putc('\n');
    }
}

static void console_handle(char c)
{
    if (c == '\r' || c == '\n') {
        g_line[g_len] = '\0';
        uart_putc('\n');
        console_execute(g_line);
        g_len = 0;
        console_prompt();
        return;
    }
    if (c == 0x7F || c == 0x08) {
        if (g_len > 0) {
            g_len--;
            uart_puts("\b \b");
        }
        return;
    }
    if (c >= 0x20 && c <= 0x7E) {
        if (g_len < LINE_MAX - 1) {
            g_line[g_len++] = c;
            uart_putc(c);
        }
    }
}

static void console_loop(void)
{
    unsigned char c;
    g_len = 0;
    console_prompt();
    for (;;) {
        c = REG8(UART_BASE);
        if (c != 0)
            console_handle((char)c);
    }
}

/* 内核入口：打印 banner，安装 M 模式 trap，启用定时器中断与 PMP，
 * 然后进入 UART 轮询控制台。 */
void kmain(void)
{
    uart_puts("\n");
    uart_puts("=====================================\n");
    uart_puts("  xarch-os v0.7 console\n");
    uart_puts("  full-system simulator: xarch-fsim\n");
    uart_puts("  UART 0x10000000  TIMER 0x10001000\n");
    uart_puts("  type 'help' for commands\n");
    uart_puts("=====================================\n");

    trap_install((void *)trap_entry);
    timer_set(512);
    irq_enable();
    pmp_init();
    klogf("BOOT", "xarch-os v0.7 uart=%x timer=%x", (unsigned)UART_BASE,
          (unsigned)TIMER_BASE);
    console_loop();
}
