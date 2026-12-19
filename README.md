# xarch 交叉工具链与操作系统原型

> 在 x86-64 Linux 上从零构建的 xarch-isa 交叉生态：C17 编译器、汇编器、链接器、归档器、
> ELF/DWARF 工具、进程级模拟器、独立全系统模拟器，以及一个可运行的 M/U 特权级操作系统原型。

- 目标架构：xarch（`e_machine = 0x0A52`，小端，LP64）
- 宿主平台：x86-64 Linux（POSIX 环境）
- 工具链版本：`xarch-toolchain 0.7.0`
- ISA 规范：spec/xarch-isa.md（v0.7）
- 仓库地址：https://github.com/JCore-Arch/XArchISA-demo
- OS 原型：`xarch-os v0.7`

---

## 0. 快速导航

- [1. 功能概览](#1-功能概览)
- [2. 交叉生态总览](#2-交叉生态总览)
- [3. xarch-isa 速览](#3-xarch-isa-速览)
- [4. 目录结构](#4-目录结构)
- [5. 快速开始](#5-快速开始)
- [6. 工具链总览](#6-工具链总览)
- [7. 运行时与系统调用](#7-运行时与系统调用)
- [8. 操作系统原型（xarch-os）](#8-操作系统原型xarch-os)
- [9. 测试与日志](#9-测试与日志)
- [10. 规范与文档](#10-规范与文档)
- [11. 当前限制（非目标）](#11-当前限制非目标)
- [12. 后续路线](#12-后续路线)
- [13. 相关入口](#13-相关入口)
- [14. 常见问题与排错](#14-常见问题与排错)
- [15. 修改与验证流程](#15-修改与验证流程)

**快速体验（约 30 秒）**：

```bash
make -j4
./tools/bin/xarch-gcc test-elf/myrelf.x.00.c -o /tmp/hello.elf
./tools/bin/xarch-sim /tmp/hello.elf
# 完整质量门禁（约 1–2 分钟）：make check
```

---

## 1. 功能概览

本项目已经完成从“指令集规范”到“工具链 + 模拟器 + 操作系统”的闭环，当前处于
**工具链闭环、可全量回归、可持续扩展的原型阶段**。

| 模块 | 核心能力 |
|---|---|
| ISA 与 ABI | xarch-isa 编码、16 位安全因子前缀、ELF/ABI、汇编语法规范 |
| 编译与链接 | C17 编译器 `xarch-cc1`、汇编器、链接器、驱动 `xarch-gcc` |
| 运行时与调试 | ELF64 可执行文件、CRT、运行时 libc 子集、DWARF v5、`objdump -S` |
| 库与动态链接 | 多源文件编译、静态库、标准 GNU 动态链接（ET_DYN/DT_NEEDED，预绑定） |
| 操作系统与全系统模拟 | M/U 特权级 OS 原型、UART 控制台、ramfs、用户态、OSLOG、全系统模拟器 |
| 扩展指令与特权隔离 | 整数 RVC、A 扩展、Zicsr 立即数、定时器抢占、PMP 隔离、非法指令/数据访问异常进入 guest trap |

回归测试覆盖：

- 11 个测试套件全部通过；`all-tests.log` 共 **231 条 PASS**（220 条用例 + 11 条套件级），**0 FAIL**；
- 全流程 `full-run.log` 共 **228 条 PASS**，**0 FAIL**；
- `test-elf/myrelf.x.00–17` **全部 18 个样例**完成 `-E/-S/-c/链接/-g/运行/反汇编/readelf/DWARF`；
- `xarch-fsim` 全系统模拟器套件 21 项 PASS；
- `make os-test` 的 xarch-os 独立测试 **58 项检查 PASS / 0 FAIL**（`logs/xarch-os.full/`）；
- `myrelf.x.00 / x10 / x17` 专项全流程各 **14 项 PASS / 0 FAIL**；
- RVC 汇编结果与 GNU as `rv64imc` **72 字节逐字节一致**；
- OS 抢占演示：两个不主动 yield 的任务由定时器轮转完成。

质量门禁（`make check`）：

| 阶段 | 结果 |
|---|---|
| 干净构建 | PASS |
| `make test` | **231 PASS / 0 FAIL** |
| `make full-test` | **228 PASS / 0 FAIL**，18 样例全通过 |
| `make os-test` | **58 PASS / 0 FAIL** |
| `make robustness-test` | **13 PASS / 0 FAIL**（截断/垃圾 ELF） |
| `make fuzz-elf` | **100 样本 × 4 工具，0 crash / 0 failure** |
| `make diff-gcc` | **5 个样例，输出与退出码全部一致** |
| `make sanitize-test` | **231 PASS**，0 runtime error / 0 ASan 报告 |

---

## 2. 交叉生态总览

```text
                    x86-64 Linux（宿主）
┌─────────────────────────────────────────────────────────────┐
│  xarch-gcc ──> xarch-cc1 ──> xarch-as ──> xarch-ar / xarch-ld │
│      │             │             │              │            │
│      └── -E/-S/-c/-g/-v/依赖生成 └── RVC/前缀   └── 静态/动态 │
└──────────────────────────────┬──────────────────────────────┘
                               │ ELF64 EM_XARCH
                               │ P0-NOP / P0-ZERO / P1-RV
              ┌────────────────┴────────────────┐
              │                                 │
      xarch-sim（进程级）                xarch-fsim（全系统）
      ELF 加载、syscall、.so             RAM/MMIO、M/U、CSR/trap
      动态加载、RVC                      UART/定时器/OSLOG
              │                                 │
              └────────── xarch-os ─────────────┘
                    控制台 / ramfs / U 模式 / 调度
```

- `xarch-sim` 不依赖目标 CPU，用宿主 syscall 模拟 Linux 风格进程环境；
- `xarch-fsim` 模拟一台最小机器，`ecall` 进入机器 trap 向量而不是宿主 syscall；
- 两者独立实现，共享同一套 ELF/ISA 约定。

---

## 3. xarch-isa 速览

### 3.1 指令格式

```text
xarch 指令 = [16-bit 因子前缀 F][RISC-V 指令 I]

F (16 bit): KIND[15:13] | ID[12:8] | PAYLOAD[7:0]
默认因子: 0x0012

I 首半字 bits[1:0] = 11  -> 32 位 RISC-V 指令 -> 总长 6 字节
I 首半字 bits[1:0] != 11 -> 16 位 RVC 指令    -> 总长 4 字节
```

- 标签、重定位、DWARF 行表均以**前缀首地址**为指令地址；
- 字节序为小端；PC 按字节寻址；分支目标 2 字节对齐；
- 默认 profile 为 **P0-NOP**，无因子时写 `0x0001`（在标准 RISC-V 上等价 `c.nop`）。

### 3.2 Profile

| Profile | 前缀 | 无因子线缆值 | 说明 |
|---|---|---|---|
| P0-NOP（默认） | 每条指令 | `0x0001` | 可被 stock RISC-V 当作 `c.nop` 跳过 |
| P0-ZERO | 每条指令 | `0x0000` | 仅 xarch 感知硬件/模拟器 |
| P1-RV | 无 | — | 纯 RISC-V，用于差分对照 |

`e_flags[1:0]` 编码 profile，`e_flags[3:2]` 编码 ABI（LP64D=3）。

### 3.3 RVC

- 支持 RV64C 整数子集：`c.addi/c.li/c.lui/c.addi4spn/c.addi16sp/c.slli/c.srli/c.srai/
  c.andi/c.sub/c.xor/c.or/c.and/c.subw/c.addw/c.mv/c.add/c.jr/c.jalr/c.j/c.beqz/c.bnez/
  c.lw/c.sw/c.ld/c.sd/c.lwsp/c.swsp/c.ldsp/c.sdsp/c.nop/c.ebreak` 等；
- `xarch-as` 已支持 `c.*` 助记符；编码与 GNU as `rv64imc` 逐字节一致；
- `xarch-sim`、`xarch-fsim` 均可执行前缀/无前缀模式下的整数 RVC；
- `xarch-objdump` 可反汇编整数 RVC；
- CA/CB 格式的 `rd'/rs1'` 按 bits 9:7 解码。

完整指令表：`spec/xarch-instructions.md`、`spec/xarch-instructions.csv`。

### 3.4 ABI

- LP64：`long`/指针 8 字节；
- 前 8 个整型/指针参数走 `a0–a7`，其余上栈；
- 返回值在 `a0`；`s0` 为帧指针；`s1–s11` 为被调用者保存；
- 调用点 `sp` 16 字节对齐；
- 栈向下增长。

### 3.5 安全因子的当前落地程度

- 工具链完整支持因子的**编码、透传、反汇编与链接**；
- 默认每条指令带 `fac(0x0012)`，但当前模拟器**只读取、不校验**；
- `spec/factor-policy.md` 中的 `xfctrl/xfepoch/xfdomain` 等策略 CSR 尚未实现；
- 因此现阶段的“安全”是**元数据平面 + 可观测性**，不是已生效的强制检查；
- 因子带来的代码体积开销约 **+50%**（同一程序 P0-NOP 59,640 B vs P1-RV 39,760 B）。

### 3.6 当前定位

| 视角 | 评价 |
|---|---|
| 教学 / 作品集 | 强：全链路打通、可复现、文档完整 |
| 安全 ISA 研究基线 | 中上：平台齐全，但因子尚未 enforcement |
| 生产级工具链 | 弱：语言子集、无优化、非 PIE |


---

## 4. 目录结构

```text
.
├── Makefile                 # 构建、测试、全量门禁入口
├── LICENSE                  # BSD-3-Clause 许可证
├── README.md                # 本文件
├── .gitignore               # 构建产物、logs、Python 缓存
├── spec/                    # ISA、因子策略、兼容矩阵、指令表
│   ├── xarch-isa.md
│   ├── factor-policy.md
│   ├── compat-matrix.md
│   ├── xarch-instructions.md
│   └── xarch-instructions.csv
├── tools/
│   ├── bin/                 # 构建产物（xarch-gcc/as/ld/...）
│   ├── common/              # 公共容器/字符串映射/ELF 边界校验
│   │   ├── xarch_strmap.*
│   │   └── xarch_elfcheck.h # 统一的 ELF 范围校验 + 对齐副本
│   ├── xarch-gcc/           # 交叉驱动、CRT、runtime libc、头文件
│   ├── xarch-cc1/           # C17 子集编译器（预处理/解析/代码生成/DWARF）
│   ├── xarch-as/            # 两遍汇编器（RVC、重定位、DWARF）
│   ├── xarch-ar/            # Unix ar 归档器
│   ├── xarch-ld/            # 静态/动态链接器
│   ├── xarch-sim/           # 进程级模拟器
│   ├── xarch-fsim/          # 独立全系统模拟器
│   ├── xarch-objdump/       # 反汇编、`-S`、符号/重定位
│   ├── xarch-readelf/       # ELF/DWARF 查看器
│   └── xarch-refenc/        # 单指令参考编码与自检
├── os/                      # xarch-os：boot/csr/trap/user/syscall/kernel.c
├── test-elf/                # myrelf.x.00–x.17 端到端样例
├── scripts/                 # 测试、全量测试、门禁、样例全流程、ISA 表生成
│   ├── run-tests.sh
│   ├── run-full-tests.sh
│   ├── run-os-tests.sh
│   ├── run-robustness-tests.sh
│   ├── run-all-checks.sh    # make check 的实现
│   ├── run-sample-full-flow.sh
│   └── gen-isa-table.py
└── tests/                   # 宿主 GCC 差分测试样例
```

---

## 5. 快速开始

### 5.1 构建

要求：Linux x86-64、`make`、C17 编译器（`cc`）、`python3`；可选
`riscv64-linux-gnu-as/objcopy`（用于 RVC 差分测试，缺失时自动 SKIP）。

```bash
make            # 构建全部工具到 tools/bin
make help       # 查看全部 target
make test       # 11 个测试套件，日志写入 logs/
make full-test  # 全体量：11 套件 + 18 个样例全流程 + RVC/OS 专项
make sanitize   # 以 ASan+UBSan 重新构建全部工具
make sanitize-test # sanitizer 构建 + 11 个套件（ASan + UBSan 严格模式）
make robustness-test # 截断/损坏 ELF 输入健壮性测试
make fuzz-elf   # ELF 变异 fuzz（100 样本 × 4 工具）
make diff-gcc   # 宿主 GCC 语义差分（5 个样例）
make check      # 全量门禁：构建+test+full+os+robustness+fuzz+diff+sanitize
make os         # 构建 os/kernel.elf
make os-run     # 构建并运行 OS（help/ver/halt）
make os-preempt # 运行 U 模式定时抢占演示
make os-pmp     # 运行 U 模式 PMP 隔离演示
make os-test    # xarch-os 独立测试（控制台/FS/U模式/抢占/PMP）
make os-console # 交互式控制台
make os-disasm  # 反汇编到 logs/os-run/
```

### 5.2 编译并运行一个 C 程序

```bash
./tools/bin/xarch-gcc test-elf/myrelf.x.00.c -o /tmp/hello.elf
./tools/bin/xarch-sim /tmp/hello.elf
```

典型输出：

```text
  >> the app starting ... ...
  >> the app exit.
```

分步使用：

```bash
./tools/bin/xarch-gcc -E test-elf/myrelf.x.00.c -o /tmp/x00.i
./tools/bin/xarch-gcc -S test-elf/myrelf.x.00.c -o /tmp/x00.s
./tools/bin/xarch-gcc -c test-elf/myrelf.x.00.c -o /tmp/x00.o
./tools/bin/xarch-gcc /tmp/x00.o -o /tmp/x00.elf

./tools/bin/xarch-objdump -d -S /tmp/x00.elf
./tools/bin/xarch-readelf -a /tmp/x00.elf
```

### 5.3 多源文件、静态库、动态库

```bash
# 多源文件 -> 一个 ELF
./tools/bin/xarch-gcc a.c b.c -o app

# 静态库
./tools/bin/xarch-gcc -c foo.c -o foo.o
./tools/bin/xarch-ar rcs libfoo.a foo.o
./tools/bin/xarch-gcc main.c -L. -lfoo -o app_static

# 共享库（标准 ELF ET_DYN + DT_NEEDED，链接期预绑定）
./tools/bin/xarch-gcc -shared foo.c -o libfoo.so
./tools/bin/xarch-gcc main.c -L. -lfoo -o app_dyn
./tools/bin/xarch-sim app_dyn
```

驱动会优先选择 `libNAME.so`，其次 `libNAME.a`。

### 5.4 全系统模拟器与 OS

```bash
./tools/bin/xarch-gcc -nostdlib -nostartfiles \
    os/boot.s os/csr.s os/trap.s os/user.s os/syscall.s os/kernel.c \
    -o os/kernel.elf

./tools/bin/xarch-fsim --stats --oslog /tmp/os.log \
    --input $'help\npreempt\nver\nhalt\n' os/kernel.elf
```

全系统模拟器参数：

```text
--trace          逐条指令/trap 跟踪
--stats          指令数、RVC 数、trap 数、UART 计数
--dump-regs      退出/步数上限时打印 x0–x31、pc 与 CSR 状态
--input STRING   非交互输入
--console        从 stdin 交互
--oslog FILE     OSLOG 输出到文件（自动创建父目录）
--oslog-echo     同时回显到 stderr
--max-steps=N    步数上限
-h/--help        帮助
-v/--version     版本
```

### 5.5 全量门禁（提交前推荐）

```bash
make check
```

串行执行 9 个阶段：干净构建 → `make test` → `make full-test` → `make os-test`
→ `make robustness-test` → `make fuzz-elf` → `make diff-gcc` → `make sanitize-test`
→ 恢复普通构建。

- 汇总：`logs/ALL-CHECKS.txt`
- 每阶段完整日志：`logs/all-checks/<step>.log`
- 任一步失败不会中断后续步骤，最终退出码反映整体结果

---

## 6. 工具链总览

| 工具 | 作用 | 常用能力/选项 |
|---|---|---|
| `xarch-gcc` | 交叉驱动 | `-E/-S/-c/-o/-I/-D/-U/-g/-v/-M*`、`-L/-l`、`-shared`、`-nostdlib/-nostartfiles`、`--prefix=nop\|zero\|none`、`-mno-prefix`、`-mfactor=`、`--emulate-riscv` |
| `xarch-cc1` | C17 子集编译器 | 预处理、结构体/联合/枚举、函数指针、变长参数、`__attribute__((constructor))`、DWARF v5 |
| `xarch-as` | 两遍汇编器 | `.text/.data/.bss/.rodata/.init/.fini`、`.byte/.half/.word/.quad`、`.align`、`.size/.type`、`fac()/.factor`、CSR（含 `csrrwi/csrrsi/csrrci`）、整数 RVC、A 扩展（`lr/sc/amo`）、`%hi/%lo/%pcrel_hi/%pcrel_lo`、DWARF 节 |
| `xarch-ar` | 归档器 | `rcs` 创建、`t` 列出、`x` 解包；GNU `//` 长名与 BSD `#1/len` |
| `xarch-ld` | 链接器 | 节合并、符号解析、重定位、静态库按需拉取、`-e`、`--base`、`--shared`、`--soname`、`DT_NEEDED`、`PT_INTERP` |
| `xarch-sim` | 进程级模拟器 | ELF 加载、RV64I+M+A+整数 RVC、CSR 读写（简化存储）、Linux 风格 syscall、标准 `.so`、`dlopen/dlsym`、`--trace/--stats/--dump-regs` |
| `xarch-fsim` | 全系统模拟器 | 64 MiB RAM、UART/定时器/shutdown/OSLOG、M/U 特权、PMP entry0（NAPOT）、CSR/trap/`mret`/`wfi`、整数 RVC、A 扩展、非法指令/CSR 进入 guest trap、数据访问 fault（load=5/store=7）、`--trace/--stats/--dump-regs`、`-v/--help` |
| `xarch-objdump` | 反汇编 | `-d/-D/-S/-h/-t/-r/-s/-g/-j`；C 源码交错 |
| `xarch-readelf` | ELF/DWARF 查看 | `-h/-l/-S/-s/-r/-d/-n/-x`、`--debug-dump=info\|abbrev\|line\|str` |
| `xarch-refenc` | 参考编码器 | `--insn`、`--factor`、`--profile`、`--selftest` |

---

## 7. 运行时与系统调用

`tools/xarch-gcc/include` 提供 glibc 形态头文件：
`stdio.h/string.h/stdlib.h/ctype.h/errno.h/unistd.h/fcntl.h/dlfcn.h/stdarg.h/stdint.h/...`。

`tools/xarch-gcc/runtime/libc.c` 提供简化实现：
`printf/vprintf/snprintf/puts/putchar`、`str*`、`mem*`、`malloc/free`、`atoi/strtol`、
`fopen/fread/fwrite/fclose`、`stat` 族、`atexit/exit` 等。

启动流程采用 glibc 风格：

```text
_start (crt/Scrt1.s)
  -> __libc_start_main(main, argc, argv,
                       __libc_csu_init, __libc_csu_fini, 0, sp)
       -> __libc_init: 绑定 stdin/stdout/stderr 与 environ
       -> __libc_csu_init -> _init -> 遍历 .init_array 构造函数
       -> main(argc, argv, environ)
       -> exit(rc)
            -> atexit 处理器（LIFO，用户注册的先执行）
            -> __libc_csu_fini -> _fini -> 遍历 .fini_array 析构函数
            -> _exit(status)
```

运行时限制：

- 2 MiB 静态堆，`free` 不回收，`realloc` 缩小时返回原指针；
- stdio 无用户态缓冲，`fflush` 为空操作；
- 单线程：`errno`、`atexit` 表均为全局状态；
- 无 TLS、信号、线程、浮点。

`xarch-sim` 实现的 syscall 子集（编号）：

```text
93 exit        64 write       63 read        57 close
62 lseek       56 openat      35 unlinkat    38 renameat
48 access      49 chdir       17 getcwd      172 getpid
173 getppid    1101 dlopen    1102 dlsym     1103 dlclose
1104 dlerror
```

---

## 8. 操作系统原型（xarch-os）

- M 模式内核，UART 轮询控制台 + 行编辑；
- ramfs：内存文件系统（`ls/cat/write/rm/fsstat`）；
- U 模式任务与系统调用：`write/yield/fs_write/fs_read/exit/getpid`；
- 两种调度演示：
  - `user`：协作式（`yield/exit` 主动切换）；
  - `preempt`：定时器中断抢占式（固定 4096 步时间片，透明保存/恢复上下文）；
- `pmp`：U 模式 PMP 隔离演示（只允许访问 RAM，访问 UART MMIO 触发 cause=7）；
- 内核通过 OSLOG MMIO 输出结构化日志；
- trap 分发支持 M 模式定时器、U 模式 ecall、U 模式定时器抢占、U 模式 load/store access fault。

控制台命令：

```text
help  echo  ls  cat  write  rm  fsstat  user  preempt  pmp
tick  uptime  clear  ver  halt
```

内存/设备映射：

| 地址 | 设备 |
|---|---|
| `0x10000000` | UART（THR/RBR/LSR） |
| `0x10001000` | mtime / mtimecmp |
| `0x10002000` | shutdown |
| `0x10003000` | OSLOG |

---

## 9. 测试与日志

### 9.1 测试体系

`make test` 运行 11 个套件：

1. ISA 表一致性（`scripts/gen-isa-table.py --check`）
2. `xarch-refenc`
3. `xarch-as`
4. `xarch-ar`
5. `xarch-ld`
6. `xarch-sim`
7. `xarch-fsim`
8. `xarch-cc1`
9. `xarch-gcc`
10. `xarch-objdump`
11. `xarch-readelf`

除 11 个套件外，还有五个门禁：

- `make sanitize-test`：ASan+UBSan 重新构建并跑 11 个套件，检查运行期 UB/越界；
- `make robustness-test`：13 项截断/垃圾 ELF 输入检查；
- `make fuzz-elf`：100 个确定性变异样本 × 4 个工具（readelf/objdump/sim/ld）；
- `make diff-gcc`：5 个 C 样例的宿主 GCC 与 xarch 输出/退出码对比；
- `make check`：干净构建 + 以上全部门禁串联，最后恢复普通构建。

`make full-test` 在此基础上归档**全部 18 个 `test-elf/myrelf.x.00–17` 样例**的完整流程：

- 每个样例：`-E`、`-S`、`-c`、链接、`-g` 链接、`xarch-sim` 运行（含 stats）；
- 每个样例：`objdump -d -S`、`readelf -a`、DWARF info/line；
- 专项：RVC 汇编语料与 GNU as 差分字节流、全系统 RVC 内核（前缀/无前缀）、
  OS 抢占演示内核/OSLOG/反汇编；
- 专项输出：`logs/xarch-os.full/`（58 项）、
  `logs/myrelf.x.NN.full.<日期>/`（`scripts/run-sample-full-flow.sh` 生成，41 项）；
- 最终写入 `logs/FINAL-SUMMARY.txt`（套件计数、全流程步骤、18 个样例运行结果）。

### 9.2 日志布局

测试脚本固定写入 `logs/`：

```text
logs/
├── README.txt                 # 日志目录索引
├── ALL-CHECKS.txt             # make check 全量门禁汇总
├── build-process.log          # make clean + make -j4
├── test-process.log           # run-full-tests.sh 外层输出
├── FINAL-SUMMARY.txt          # 最终统计 + 18 个样例结果
├── all-tests.log              # 11 个套件汇总
├── full-run.log               # 全流程步骤与 PASS/FAIL
├── isa-table-test.log
├── xarch-*-test.log           # 各工具套件
├── xarch-*-runtime.log        # 工具运行过程
├── all-checks/                # make check 各阶段完整日志
├── robustness/                # ELF 健壮性测试（SUMMARY/process/样本）
├── fuzz-elf/                  # ELF 变异 fuzz（SUMMARY + 失败样本，若有）
├── diff-gcc/                  # 宿主 GCC 差分（每样例 .out/.err/.diff + SUMMARY）
├── myrelf.x.NN.full.<日期>/    # 单样例全流程日志（run-sample-full-flow.sh）
├── xarch-os.full/             # xarch-os 独立测试（58 项检查）
└── intermediate/
    ├── README.txt             # 中间产物索引
    ├── samples/myrelf.x.00–17/ # 18 个样例的全流程产物
    ├── rvc_corpus.* / fsim_rvc*# RVC 专项
    └── os_preempt.*           # OS 定时抢占专项
```

典型全量测试汇总输出（`logs/FINAL-SUMMARY.txt`）：

```text
all-tests exit=0   PASS 231 行（220 用例 + 11 套件级）  FAIL 0
full-run  exit=0   PASS 228 行                        FAIL 0
18 个 myrelf.x.00–17 样例全部 PASS
```

### 9.3 快速验证矩阵

| 验证项 | 命令 | 期望 | 输出日志 |
|---|---|---|---|
| 干净构建 | `make clean && make -j4` | 退出码 0 | `logs/build-process.log` |
| 工具套件 | `make test` | 11 套件、231 PASS 行、0 FAIL | `logs/all-tests.log`、`logs/xarch-*-test.log` |
| sanitizer 套件 | `make sanitize-test` | 11 套件全 PASS，0 runtime error / 0 ASan 报告 | `logs/all-tests.log` |
| ELF 健壮性 | `make robustness-test` | 13 项检查 PASS（截断/垃圾输入均被拒绝） | `logs/robustness/SUMMARY.txt` |
| ELF fuzz | `make fuzz-elf` | 100 样本 × 4 工具，0 crash / 0 failure | `logs/fuzz-elf/SUMMARY.txt` |
| GCC 差分 | `make diff-gcc` | 5 样例输出/退出码一致 | `logs/diff-gcc/SUMMARY.txt` |
| 全量门禁 | `make check` | 9 阶段全 PASS | `logs/ALL-CHECKS.txt` |
| 全体量全流程 | `make full-test` | 228 PASS 行、18 样例全 PASS | `logs/full-run.log`、`logs/FINAL-SUMMARY.txt` |
| x00 / x10 / x17 专项全流程 | `bash scripts/run-sample-full-flow.sh NN` | 41 项检查 PASS | `logs/myrelf.x.NN.full.<日期>/SUMMARY.txt` |
| xarch-os 独立测试 | `make os-test` | 58 项检查 PASS | `logs/xarch-os.full/SUMMARY.txt` |
| RVC 差分 | `make test`（as 套件） | 与 GNU as 72 字节一致 | `logs/xarch-as-test.log` |
| A 扩展差分 | `make test`（as 套件） | 与 GNU as 88 字节一致 | `logs/xarch-as-test.log` |
| OS 抢占 | `make test`（fsim 套件） | `preemptA/B start/done` | `logs/xarch-fsim-test.log` |

### 9.4 推荐日志阅读顺序

1. `logs/ALL-CHECKS.txt`：先看全量门禁 9 个阶段是否全 PASS；
2. `logs/FINAL-SUMMARY.txt`：看 0 FAIL、18 样例结果；
3. `logs/all-tests.log`：定位失败的套件；
4. `logs/xarch-<tool>-test.log`：看具体断言；
5. `logs/intermediate/samples/<样例>/`：看 `.s/.o/.elf/objdump-dS/readelf`；
6. `logs/xarch-os.full/SUMMARY.txt`：xarch-os 独立测试；
7. `logs/myrelf.x.NN.full.<日期>/SUMMARY.txt`：单样例全链路。

---

## 10. 规范与文档

| 文档 | 内容 |
|---|---|
| `spec/xarch-isa.md` | 指令流、因子前缀、ELF/ABI、汇编语法、可观测契约 |
| `spec/factor-policy.md` | 安全因子的威胁模型、字段语义、检查策略 |
| `spec/xarch-instructions.md/.csv` | xarch-isa 全指令表（含 RVC） |
| `spec/compat-matrix.md` | 语言/工具/库兼容矩阵 |
| `LICENSE` | BSD-3-Clause 许可证 |

---

## 11. 当前限制（非目标）

- `xarch-cc1`：不支持 `switch/case`、`goto`、位域、浮点、结构体/联合按值传参和返回、
  静态局部变量、**多维数组**（如 `int a[2][3]`）与**局部数组初始化**（如 `int a[5]={1,2,3,4,5}`，
  仅支持字符串初始化）等；`-O*` 仅接受不优化；
- 预处理：`#if` 常量表达式支持有限；
- `xarch-as`：无 F/D 扩展；支持 A 扩展与整数 RVC；RVC 标签分支仅支持同节目标；
- `xarch-ld`：无 PLT/GOT/懒绑定/符号版本/链接脚本/松弛；
- 动态链接：链接期预绑定，共享对象固定基址 `0x80000`，不运行模块构造/析构；
- `xarch-sim`：无浮点/信号/完整 `mmap`；A 扩展为单 hart 简化实现；syscall 为子集；
- `xarch-fsim` / OS：单 hart、无浮点、无 MMU；A 扩展为单 hart 简化实现；PMP 仅 entry0（NAPOT，U 模式允许全部 RAM、禁止 MMIO），无 per-task 内存隔离；ramfs 不持久化；
  抢占为固定时间片、无优先级；U 模式上下文不保存 `tp/gp`；
- 运行时：2 MiB 静态堆、`free` 不回收、stdio 无缓冲、单线程全局 `errno/atexit`、无 TLS/信号/线程；
- 工具链产物：非 PIE（固定基址 `0x10000`）、`.so` 固定 `0x80000`、无 ASLR、无栈保护/RELRO；
- 安全因子：工具链完整透传，但模拟器不校验；`xfctrl/xfepoch` 等策略 CSR 尚未实现；
- 性能：`-O*` 仅接受不优化，代码生成是教学用 O0 风格。

---

## 12. 后续路线

### P0：可信度（已完成）

- ELF 边界校验 + 对齐访问（`xarch_elfcheck.h`）；
- 常量折叠溢出修复；
- `make sanitize-test` / `make robustness-test` / `make check`；
- glibc 风格 `__libc_start_main` 与 `atexit/exit`。

### P1：研究地基

1. **安全因子落地**：在 `xarch-fsim` 实现 `xfctrl/xfepoch/xfdomain` 与至少一类检查（CFI 或 MEMTAG）；
2. **编译器按类别发因子**：当前所有指令统一 `0x0012`；
3. **RVC 接入代码生成**：当前 C 编译器只发 32 位指令；
4. **PIE/ASLR 与栈保护**：至少作为对照实验；
5. **语言补全**：`switch/case`、`goto`、浮点、结构体按值传参、多维数组。

### P2：平台化与论文素材

6. 形式语义（Sail/ASL）与规范→实现 refinement；
7. FPGA/开源核原型与面积/频率/功耗；
8. 基准（SPEC/MiBench 子集）、攻击语料（ROP/JOP/UAF）与开销分解；
9. CI。

---

## 13. 相关入口

```bash
make                 # 构建
make help            # 查看 target
make test            # 全量套件
make full-test       # 全体量 + 中间产物
make robustness-test # 截断/损坏 ELF 健壮性
make fuzz-elf        # ELF 变异 fuzz（100 样本）
make diff-gcc        # 宿主 GCC 语义差分（5 个样例）
make sanitize-test   # ASan+UBSan 全量套件
make check           # 全量门禁（构建+test+full+os+robustness+fuzz+diff+sanitize）
make fsim-test       # 只跑 xarch-fsim 套件
bash scripts/run-sample-full-flow.sh NN  # 单样例全流程
make os              # 构建 OS
make os-run          # 脚本运行 OS
make os-preempt      # 定时抢占演示
make os-pmp          # PMP 隔离演示
make os-test         # xarch-os 独立测试
make os-console      # 交互式控制台
make os-disasm       # OS 反汇编
make isa-table       # 重新生成指令表
make isa-table-check # 校验指令表
make distclean       # clean + clean-logs
```

- 规范：`spec/`
- 样例：`test-elf/myrelf.x.00.c` … `myrelf.x.17.c`
- 测试输出：`logs/`（运行测试时自动生成）

---

## 14. 常见问题与排错

**Q1：为什么 `-O2` 没有优化效果？**
`xarch-cc1` 是教学用 O0 风格代码生成，`-O*` 仅被接受、不参与优化。

**Q2：程序运行报 `step limit reached`？**
`xarch-sim` 默认 2000 万步、`xarch-fsim` 默认 5000 万步。用 `--max-steps=N`
提高；若仍卡住，通常是死循环或等待输入。

**Q3：`xarch-fsim` 只显示 banner，输入不生效？**
直接 `printf ... | xarch-fsim` 不会读取 stdin：
- 脚本输入用 `--input STRING`；
- 交互输入用 `--console`。

**Q4：手写 RVC 的 `c.bnez` 回跳跑飞？**
前缀模式下 RVC 总长 4 字节，无前缀模式为 2 字节。手写 `.half` 时偏移要分别为
`-4` / `-2`；使用 `c.*` 助记符 + 标签则由汇编器计算。

**Q5：`c.j` 报 “target must be defined in the same section”？**
当前 RVC 标签分支只支持同节目标；跨节/外部目标请改用 32 位 `j`。

**Q6：动态库加载失败？**
动态可执行文件通过 `DT_NEEDED` 查找 `.so`；请在对应目录运行，或用 `-L/-l`
构建，并确认 SONAME/文件名一致。

**Q7：`make full-test` 日志很大？**
它覆盖 18 个样例的 `.s/.o/.elf/反汇编/readelf/DWARF` 与 RVC/OS 专项，当前约 36 MB；
不需要时清理 `logs/` 即可。

**Q8：找不到 `logs/`？**
源码仓库默认不包含 `logs/`，执行 `make test` 或 `make check` 后会自动在根目录生成。

**Q9：`make test`、`make full-test`、`make check` 有什么区别？**
- `make test`：11 个工具套件（231 PASS）；
- `make full-test`：11 套件 + 18 个样例全流程 + RVC/OS 专项（228 PASS）；
- `make check`：干净构建 + test + full-test + os-test + robustness + fuzz + diff-gcc + sanitize，最后恢复普通构建，汇总见 `logs/ALL-CHECKS.txt`。

**Q10：为什么 `make sanitize` 之后要重新 `make`？**
`sanitize` 会把 `tools/bin/*` 替换为 ASan/UBSan 版本；`make check` 的最后一步会自动恢复普通构建。手工执行 `make sanitize` 后请再跑一次 `make`。

**Q11：使用 `-nostartfiles` 或自己写 `_start` 时怎么启动 libc？**
正常路径由 `crt/Scrt1.s` 调用 `__libc_start_main`。若自定义 `_start`，需自行整理 `argc/argv` 并调用
`__libc_start_main(main, argc, argv, init, fini, 0, sp)`，或至少调用 `__libc_init(envp)`。

**Q12：截断/损坏的 ELF 会让工具崩溃吗？**
不会。`xarch-ld/sim/objdump/readelf/fsim` 解析前都会调用 `xarch_elfcheck.h` 的范围校验；可用
`make robustness-test` 复现 13 项拒绝检查。

**Q13：如何只跑一个样例的全流程？**
```bash
bash scripts/run-sample-full-flow.sh 11
# 输出到 logs/myrelf.x.11.full.<日期>/
```

---

## 15. 修改与验证流程

1. **建立基线**：`make clean && make -j4 && make test`；
2. **先写失败用例**：最小化到 C/汇编/工具选项；
3. **实现修改**：保持 C17、`-Wall -Wextra -pedantic -Werror`；
4. **分层验证**：
   - 工具套件：`make test`；
   - 内存/UB 检查：`make sanitize-test`（ASan+UBSan，建议在改动 ELF/常量求值后必跑）；
   - 输入健壮性：`make robustness-test`（截断/损坏 ELF）；
   - 全量门禁：`make check`（一次跑完构建/test/full/os/robustness/sanitize）；
   - 全体量：`make full-test`（18 样例 + RVC/OS）；
   - 全系统：`make os-test`（日志生成到 `logs/xarch-os.full/`）；
5. **更新文档**：`README.md`、`spec/compat-matrix.md`；

---

本项目是教学/研究导向的从零实现原型，重点在于把 **ISA → 编译 → 汇编 → 链接 → ELF/DWARF →
模拟器 → 操作系统** 的每一层都打通并可观测、可回归。许可证：BSD-3-Clause，详见 `LICENSE`。
