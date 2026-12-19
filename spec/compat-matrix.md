# xarch 兼容矩阵

- 版本：v0.7
- 状态：基线规范
- 关联文档：`spec/xarch-isa.md`（编码、ELF、ABI 基础）
- 基线语言：**C17（ISO/IEC 9899:2018）**

> 本文件定义“最低兼容集”（minimum compatibility set）：实现 **至少** 支持表中标为
> `M`（必须）或给出最低级别（L0–L3）的项；允许实现为超集，但不得改变已定义项的
> 语义、参数名或退出码。
> 表中 L0–L3 为分级兼容目标矩阵；当前 v0.7 原型已实现的子集边界以各节实现说明及 README.md §11 为准。

---

## 0. “对齐”的定义

与 GNU 工具链“对齐”分四层，逐层增强，不追求 bug-for-bug：

| 层次 | 内容 | 说明 |
|---|---|---|
| A1 名称 | 程序名相同或可按 triplet 前缀调用 | `xarch-linux-gnu-gcc` / 软链 `gcc` |
| A2 参数 | 表中参数被接受且语义一致 | 未列出的参数可拒绝（非 0 退出） |
| A3 产物 | 产物格式与 ABI 符合 `xarch-isa.md` | ELF、重定位、DWARF |
| A4 行为 | 相同输入产生等价可观测结果 | 输出文本/退出码/生成的机器行为 |

兼容级别（与 ISA 规范 §9.3 一致）：

| 级别 | 名称 | 工具链范围 | libc | 验收 |
|---|---|---|---|---|
| L0 | 裸机 | cc + as + ld，`-ffreestanding` | 无 | 裸机 hello 在 qemu 跑通 |
| L1 | 静态 C | cc + as + ld + ar/nm/objdump/readelf | 最小静态 libc + libm | coreutils 子集静态运行 |
| L2 | 动态 + POSIX | 完整 binutils + 动态链接 | 共享 libc + `ld.so` + POSIX 子集 | bash/coreutils 动态运行、dlopen |
| L3 | 自举 + 并发 | 全部 | pthread/TLS/完整 locale | 自举编译自身、pthread 测试 |

---

## 1. C 语言子集（C17）

### 1.1 语言特性

| 类别 | 特性 | 最低级别 | 说明 |
|---|---|---|---|
| 预处理 | `#include`（`""` 与 `<>`）、`#define` 对象/函数宏 | L0 | |
| 预处理 | 可变参数宏 `...` / `__VA_ARGS__` | L0 | |
| 预处理 | `#` 字符串化、`##` 连接 | L0 | |
| 预处理 | `#if/#ifdef/#ifndef/#elif/#else/#endif` | L0 | |
| 预处理 | `#line`、`#error`、`#pragma once` | L0 | |
| 预处理 | `_Pragma` | L1 | |
| 预处理 | `#pragma pack` | 可选 | L2 |
| 预处理 | `__has_include` | 可选 | 建议 L1 提供 |
| 预处理 | `#include_next` | 可选 | L2 |
| 类型 | `void`、`_Bool`、`char`/`signed char`/`unsigned char` | L0 | `char` 为 unsigned，见 §1.4 |
| 类型 | `short/int/long/long long` 及 unsigned | L0 | |
| 类型 | `float`、`double` | L0 | IEEE-754 binary32/binary64 |
| 类型 | `long double` | L1 | 默认 binary128；`-mlong-double=64` 可降级 |
| 类型 | 枚举、结构体、联合体 | L0 | |
| 类型 | 位域 | L1 | 布局见 §1.4 |
| 类型 | 指针、定长数组 | L0 | |
| 类型 | 柔性数组成员 | L1 | |
| 类型 | 变长数组（VLA） | 可选 | 未实现时定义 `__STDC_NO_VLA__` |
| 类型 | `_Atomic` 类型与限定符 | 可选 | 未实现时定义 `__STDC_NO_ATOMICS__`，目标 L3 |
| 类型 | `_Complex` / `_Imaginary` | 不支持 | 定义 `__STDC_NO_COMPLEX__`；v1 不实现 |
| 类型 | `_Alignas` / `_Alignof` | L1 | |
| 类型 | `_Static_assert` | L1 | |
| 类型 | `_Noreturn` | L1 | |
| 类型 | `_Thread_local` | 可选 | 目标 L3 |
| 类型 | `_Generic` | L1 | |
| 类型 | `restrict` / `const` / `volatile` | L0 | |
| 类型 | `typedef`、`inline` | L1 | |
| 表达式 | 全部 C17 运算符、整数提升、常规算术转换 | L0 | |
| 表达式 | `sizeof`、`_Alignof`、`offsetof` | L0 | |
| 表达式 | 复合字面量 | L1 | |
| 表达式 | 指定初始化器（`.f=`、`[i]=`） | L1 | |
| 表达式 | 函数调用、可变参数函数、函数指针 | L1 | |
| 表达式 | 递归 | L1 | |
| 语句 | `if/else/switch/for/while/do/break/continue/return/goto/label` | L0 | |
| 函数 | 原型、`main` 的标准形式、`__func__` | L0 | |
| 函数 | 旧式（K&R）函数定义 | 可选 | 已过时，建议仅接受不推荐 |
| 扩展 | `__attribute__` 子集 | L0 | 见 §1.5 |
| 扩展 | 内联汇编 `asm` / `__asm__` | L0 | 系统调用必需 |
| 扩展 | `typeof` / `__typeof__` | L1 | 大量头文件依赖 |
| 扩展 | 语句表达式 `({ ... })` | 可选 | L2 |
| 扩展 | `__auto_type` | 可选 | L2 |
| 扩展 | `__int128` / `unsigned __int128` | 可选 | L2，GCC 扩展 |
| 扩展 | 嵌套函数、`__label__`、计算 goto | 不支持 | 非目标 |

### 1.2 可选特性宏

| 宏 | 何时定义 | 说明 |
|---|---|---|
| `__STDC_NO_VLA__` | 未实现 VLA 时 | L0–L1 默认定义 |
| `__STDC_NO_ATOMICS__` | 未实现 `_Atomic` 时 | L0–L2 默认定义 |
| `__STDC_NO_COMPLEX__` | 未实现复数时 | v1 恒定义 |
| `__STDC_NO_THREADS__` | 未提供 `<threads.h>` 时 | L0–L2 默认定义 |
| `__STDC_IEC_559__` | float/double 符合 IEC 60559 时 | L1 起定义 |
| `__STDC_IEC_559_COMPLEX__` | 复数符合时 | v1 不定义 |
| `__STDC_ISO_10646__` | `wchar_t` 为 Unicode 时 | L3 可选 |
| `__STDC_UTF_16__` / `__STDC_UTF_32__` | 对应编码转换可靠时 | L3 可选 |

### 1.3 预定义宏

| 宏 | 值 | 级别 |
|---|---|---|
| `__STDC__` | `1` | L0 |
| `__STDC_VERSION__` | `201710L` | L0 |
| `__STDC_HOSTED__` | hosted=1；`-ffreestanding` 时为 0 | L0 |
| `__FILE__` / `__LINE__` / `__DATE__` / `__TIME__` / `__func__` | 标准语义 | L0 |
| `__xarch__` | `1` | L0 |
| `__xarch_xlen` | `64`（v1 仅 RV64） | L0 |
| `__xarch_isa` | `"xarch1p0"` | L0 |
| `__xarch_isa_major` / `__xarch_isa_minor` | `1` / `0` | L0 |
| `__xarch_prefix_nop` / `__xarch_prefix_zero` / `__xarch_no_prefix` | 按 profile 定义其一为 1 | L0 |
| `__xarch_abi_lp64d` | `1` | L0 |
| `__xarch_cc` | `1`（本实现标识） | L0 |
| `__CHAR_BIT__` | `8` | L0 |
| `__CHAR_UNSIGNED__` | `1` | L0 |
| `__SIZEOF_*`、`__BYTE_ORDER__`、`__ORDER_LITTLE_ENDIAN__` | 见 §1.4 | L0 |
| `__BIGGEST_ALIGNMENT__` | `16` | L0 |

**关于 `__riscv`**：

- 默认 **不定义** `__riscv*`。因为 xarch 的汇编/目标文件与 RISC-V 不同，定义它会让第三方代码走进错误的汇编路径。
- 提供 `-mdefine-riscv` 逃生开关：定义 `__riscv=1`、`__riscv_xlen=64`、`__riscv_float_abi_double=1`，仅用于纯 C 且仅做特性探测的场景。
- 默认 **不定义** `__GNUC__`。提供 `-mgnu-compat` 时定义保守的 `__GNUC__=4`、`__GNUC_MINOR__=0`，供依赖 `#ifdef __GNUC__` 的第三方头文件使用。

### 1.4 数据模型与实现定义行为（RV64 / LP64D，已实测 RISC-V psABI）

| 属性 | 值 | 说明 |
|---|---|---|
| 字节序 | little-endian | 仅支持小端 |
| `char` 符号性 | **unsigned** | 与 RISC-V psABI 一致（`__CHAR_UNSIGNED__=1`） |
| `short` | 2 字节 / 对齐 2 | |
| `int` | 4 / 4 | |
| `long` | 8 / 8 | |
| `long long` | 8 / 8 | |
| 指针 | 8 / 8 | |
| `float` | 4 / 4 | IEEE-754 binary32 |
| `double` | 8 / 8 | IEEE-754 binary64 |
| `long double` | 16 / 16 | IEEE-754 binary128（mantissa 113，maxexp 16384）；`-mlong-double=64` 时降为 double |
| `wchar_t` | 4 / 4，signed | `__WCHAR_MAX__=0x7fffffff` |
| `size_t` | 8，unsigned long | |
| `ptrdiff_t` | 8，signed long | |
| `intmax_t` / `uintmax_t` | 8 | |
| `time_t` | 8，signed | |
| `off_t` | 8，signed | |
| `va_list` | 8 | 原型实现为 `char *`（简化变长参数 ABI，见 ISA §8.4） |
| `max_align_t` 对齐 | 16 | |
| 结构体对齐 | 取成员最大对齐，尾部填充 | |
| 位域 | 小端；从低位向高位分配；不跨存储单元 | 具体规则在头文件注释中固定 |
| 有符号右移 | 算术右移 | |
| 有符号溢出 | 未定义（编译器可假定不发生） | `-fwrapv` 可改为回绕（可选） |
| 整数除法 | 向零截断 | C99 起规定 |
| 浮点环境 | 默认 round-to-nearest；`-ffast-math` 可改变 | |
| `-mlong-double=64` | 与默认 ABI 不兼容 | 仅用于 L0/L1 极简构建；产物在 `e_flags` 中标记（待定） |

> v1 仅支持 RV64（`__xarch_xlen=64`，ABI `lp64d`）。RV32/ILP32D 预留，不在 v1 范围
> （实测 `-mabi=ilp32d` 需要 rv32 基线）。

### 1.5 扩展子集

**`__attribute__` 必须支持（L1）**：

`aligned`、`packed`、`section`、`used`、`unused`、`noreturn`、`weak`、`alias`、
`visibility`、`constructor`、`destructor`、`format`、`nonnull`、`pure`、`const`、
`malloc`、`warn_unused_result`、`fallthrough`、`deprecated`。

**`__builtin_*` 必须支持（L1）**：

`__builtin_expect`、`__builtin_unreachable`、`__builtin_trap`、`__builtin_offsetof`、
`__builtin_constant_p`、`__builtin_memcpy`、`__builtin_memset`、`__builtin_alloca`、
`__builtin_types_compatible_p`、`__builtin_choose_expr`、`__builtin_va_*`。

**内联汇编约束（L1）**：

`"r"`、`"m"`、`"i"`、`"I"`、`"J"`、`"K"`、`"n"`、`"f"`、`"0"`–`"9"`、`"&"`、`"memory"`、`"cc"`。
`asm goto` 可选（L2）。

### 1.6 明确不支持

- C23 特性（`typeof` 关键字化、`nullptr`、`auto` 新语义、`#embed`、`__VA_OPT__` 等）。
- GNU 扩展：嵌套函数、`__label__`、计算 goto、`__builtin_apply`、`cleanup` 属性、`__attribute__((vector_size))`（可选 L3）。
- LTO、插件、OpenMP、sanitizer、`-fprofile-*`。
- 与某版本 GCC 的 bug 级兼容。

---

## 2. 编译器参数最低兼容集

### 2.1 driver（`gcc` / `xarch-linux-gnu-gcc`）

| 类别 | 参数 | 级别 | 说明 |
|---|---|---|---|
| 输入输出 | `-c`、`-S`、`-E`、`-o`、`-x` | L0 | |
| 输入输出 | 多输入：多个 `.c/.s/.o` 一次链接为一个 ELF；多输入 `-S/-c` 按基名分别产出 | L0 | `-o` 配 `-S/-c/-E` 时仅允许单输入 |
| 输入输出 | `-pipe`、`-save-temps` | 可选 | |
| 输入输出 | `@file` 响应文件 | L1 | |
| 预处理 | `-I`、`-isystem`、`-iquote`、`-idirafter` | L0 | |
| 预处理 | `-D`、`-U`、`-include`、`-imacros`、`-undef`、`-nostdinc` | L0 | |
| 预处理 | `-M`、`-MM`、`-MD`、`-MMD`、`-MF`、`-MT`、`-MQ`、`-MP` | L1 | 依赖生成 |
| 预处理 | `-P`、`-C`、`-CC` | 可选 | |
| 语言 | `-std=c17` | L0 | 默认 |
| 语言 | `-std=gnu17` | L1 | 允许 §1.5 扩展 |
| 语言 | `-std=c11` | L1 | 兼容别名 |
| 语言 | `-pedantic`、`-pedantic-errors` | L1 | |
| 诊断 | `-Wall`、`-Wextra`、`-Werror`、`-w`、`-Wno-*` | L1 | |
| 诊断 | `-fdiagnostics-color=auto\|always\|never` | 可选 | |
| 诊断 | `-fmax-errors=N` | 可选 | |
| 优化 | `-O0`、`-O1`、`-O2`、`-O3`、`-Os`、`-Og` | L1 | `-O2` 以上不保证与 GCC 代码质量等价 |
| 优化 | `-fno-inline`、`-fomit-frame-pointer` / `-fno-omit-frame-pointer` | L1 | |
| 优化 | `-fstrict-aliasing` / `-fno-strict-aliasing` | L1 | |
| 优化 | `-ffreestanding`、`-fno-builtin`、`-fno-common` | L0 | |
| 优化 | `-fPIC`、`-fpic`、`-fPIE`、`-fpie` | L2 | |
| 调试 | `-g`、`-g0`、`-g1`、`-g2`、`-g3` | L1 | |
| 调试 | `-gdwarf-5` | L1 | 默认 DWARF 5 |
| 目标 | `-march=xarch1p0` | L0 | 基础扩展：I M A F D C Zicsr Zifencei |
| 目标 | `-mabi=lp64d` | L0 | v1 唯一 ABI |
| 目标 | `-mcmodel=medlow\|medany` | L1 | 默认 medlow；PIE 建议 medany |
| 目标 | `--prefix=nop\|zero\|none` | L0 | 见 ISA 规范 §2.2 |
| 目标 | `-mno-prefix` | L0 | P1-RV 纯 RISC-V |
| 目标 | `-mfactor=0xN\|none` | L1 | 默认因子（项目默认 `0x0012`） |
| 目标 | `-mrelax` / `-mno-relax` | L2 | v1 默认 `-mno-relax` |
| 目标 | `-mlong-double=128\|64` | L1 | 默认 128 |
| 目标 | `-mstrict-align` | 可选 | 避免非对齐访问 |
| 目标 | `-mdefine-riscv`、`-mgnu-compat` | 可选 | 兼容逃生开关 |
| 链接 | `-static`、`-shared`、`-pie`、`-no-pie` | L1/L2 | |
| 链接 | `-nostdlib`、`-nostartfiles`、`-nodefaultlibs` | L0 | |
| 链接 | 静态库：`xarch-ar rcs/t/x`、`-L DIR`、`-lNAME`、直接 `.a` 输入 | L0 | 成员按未定义符号按需拉取 |
| 链接 | 动态库：`-shared`、`-L/-l` 优先 `.so`、`DT_NEEDED`、`dlopen/dlsym` | L0（预绑定） | 标准 ET_DYN/PT_DYNAMIC/dynsym/dynstr/hash；无 PLT/GOT/懒绑定/符号版本 |
| 链接 | `-L`、`-l`、`-Wl,`、`-T`、`-e`、`-rdynamic` | L1 | |
| 查询 | `-v`、`--version`、`-dumpmachine`、`-dumpversion`、`-print-file-name=`、`-print-prog-name=`、`-print-search-dirs` | L1 | `-dumpmachine` 输出 `xarch-linux-gnu` |

> **当前实现覆盖**：`xarch-gcc` 已实现 `-c/-S/-E/-o/-x`、`-I/-isystem/-D/-U/-include`、
> `-M/-MM/-MD/-MMD/-MF/-MT/-MQ/-MP`（头文件依赖收集、`-MP` 伪目标、缺省 `.d` 命名与 GCC 一致）、
> `-Wl,`/`-Xlinker`/`-Wa,`/`-Wp,`/`-Xpreprocessor` 透传、`-###` 干跑，以及全部查询类参数；
> `-M/-MM` 仅输出依赖不编译，`-MD/-MMD` 在编译或链接同时写依赖文件；其余优化、目标与链接
> 参数按 L1/L2 语义接受或忽略。`-v` 按 GCC 形式输出配置横幅（`Using built-in specs.`、
> `Target`、`Configured with`、`Thread model`、`gcc version`、`COLLECT_GCC_OPTIONS`），
> 随后回显实际执行的子命令；无输入时仅打印配置并成功退出。全部子工具统一支持
> `-v`/`--version`（版本信息来自 `tools/common/xarch_version.h`）。

### 2.2 退出码与诊断

| 情形 | 退出码 |
|---|---|
| 成功 | `0` |
| 编译/汇编/链接错误 | `1` |
| 工具内部致命错误（非法状态） | `2` |

- 诊断输出到 `stderr`，格式 SHOULD 兼容 `file:line:col: error: message`。
- `-Werror` 将警告升级为错误（退出码 1）。
- 同一输入在相同参数下 MUST 产生相同产物（确定性；时间戳可由 `SOURCE_DATE_EPOCH` 固定）。

### 2.3 环境变量

| 变量 | 级别 | 说明 |
|---|---|---|
| `TMPDIR` | L0 | 临时文件目录 |
| `CPATH`、`C_INCLUDE_PATH` | L1 | 头文件搜索 |
| `LIBRARY_PATH` | L1 | 库搜索 |
| `SOURCE_DATE_EPOCH` | 可选 | 可复现构建 |

---

## 3. 汇编器（`as`）

### 3.1 参数

| 参数 | 级别 | 说明 |
|---|---|---|
| `-o FILE` | L0 | 输出 |
| `-I DIR` | L0 | `.include` 搜索 |
| `-march=xarch1p0` | L0 | |
| `-mabi=lp64d` | L0 | |
| `--prefix=nop\|zero\|none` | L0 | |
| `-mno-prefix` | L0 | P1-RV |
| `-mfactor=0xN\|none` | L1 | 项目默认 `0x0012` |
| `-mrelax` / `-mno-relax` | L2 | 默认关闭 |
| `-g`、`--gdwarf-5` | L1 | 调试信息 |
| `-L` | L1 | 局部符号保留 |
| `--defsym SYM=EXPR` | L1 | |
| `-MD FILE` | L1 | 依赖生成 |
| `-al` / `-ah` | 可选 | 列表文件 |
| `-W`、`--fatal-warnings` | L1 | |
| `-v`、`--version` | L1 | |
| `--32` / `--64` | 可选 | v1 仅 64 |

### 3.2 伪指令（directive）子集

| 类别 | 必须支持（级别） |
|---|---|
| 段 | `.text`、`.data`、`.bss`、`.rodata`、`.section`、`.pushsection`/`.popsection`、`.previous`、`.subsection`（L0） |
| 符号 | `.globl`/`.global`、`.local`、`.weak`、`.hidden`、`.protected`、`.internal`、`.type`、`.size`、`.extern`（L0） |
| 符号 | `.set`、`.equ`、`.eqv`、`.comm`、`.lcomm`（L1） |
| 数据 | `.byte`、`.short`/`.hword`、`.word`/`.long`、`.quad`、`.zero`、`.space`/`.skip`（L0） |
| 数据 | `.ascii`、`.asciz`/`.string`、`.float`、`.double`、`.uleb128`、`.sleb128`（L1） |
| 对齐 | `.align`、`.balign`、`.p2align`（L0）；`.org`（可选 L2） |
| 条件 | `.if`、`.ifdef`、`.ifndef`、`.else`、`.elseif`、`.endif`（L1） |
| 宏 | `.macro`/`.endm`、`.irp`/`.endr`、`.rept`/`.endr`、`.exitm`、`.include`（L1） |
| 调试/CFI | `.file`、`.loc`、`.cfi_startproc`、`.cfi_endproc`、`.cfi_def_cfa`、`.cfi_offset`、`.cfi_*` 子集（L1） |
| xarch | `fac(N)`、`.factor N\|none\|default`、`.option xarch_prefix_nop\|xarch_prefix_zero\|xarch_no_prefix\|xarch_nocross`、`.option rvc\|norvc`、`.option push\|pop`（L0） |
| 其它 | `.option`、`.attribute`（可选）、`.insn`（可选） |

### 3.3 重定位表达式

| 表达式 | 级别 | 用途 |
|---|---|---|
| `%hi(sym)`、`%lo(sym)` | L0 | 绝对地址高低位 |
| `%pcrel_hi(sym)`、`%pcrel_lo(label)` | L0 | PC 相对 |
| `%got_pcrel_hi(sym)` | L2 | GOT |
| `%tprel_hi(sym)`、`%tprel_lo(sym)`、`%tprel_add(sym)` | L2 | TLS |
| `%tls_ie_pcrel_hi(sym)`、`%tls_gd_pcrel_hi(sym)` | L2 | TLS 模型 |
| 符号算术 `+ - * / & \| ~` | L0 | 常量表达式 |

### 3.4 退出码

同 §2.2：`0` 成功、`1` 错误、`2` 内部致命。

---

## 4. 链接器（`ld`）

### 4.1 参数

| 参数 | 级别 | 说明 |
|---|---|---|
| `-o FILE` | L0 | 输出 |
| `-T SCRIPT`、`-e ENTRY` | L0 | 链接脚本/入口 |
| `-L DIR`、`-l LIB` | L0 | 库搜索 |
| `-r` / `--relocatable` | L1 | 部分链接 |
| `-static` | L1 | |
| `-shared` / `-Bshareable` | L2 | |
| `-pie` / `-no-pie` | L2 | |
| `--gc-sections` / `--no-gc-sections` | L1 | |
| `-Map FILE`、`-M` | L1 | map 文件 |
| `-s`、`-S`、`--strip-all`、`--strip-debug` | L1 | |
| `-z relro`、`-z now`、`-z noexecstack`、`-z execstack` | L2 | 安全默认 |
| `--note` / `--no-note` | L2 | `.note.xarch` + `PT_NOTE`（默认开） |
| `--phdr` / `--no-phdr` | L2 | `PT_PHDR`（默认开） |
| `--gnu-stack` / `--no-gnu-stack` | L2 | `PT_GNU_STACK`（默认 RW） |
| `--hash-style=sysv\|gnu\|both` | L2 | 默认 `gnu` |
| `--as-needed` / `--no-as-needed` | L2 | |
| `--start-group` / `--end-group` | L1 | |
| `--whole-archive` / `--no-whole-archive` | L1 | |
| `-u SYM`、`--defsym SYM=EXPR` | L1 | |
| `--section-start`、`-Ttext`、`-Tdata`、`-Tbss` | L1 | |
| `--dynamic-linker PATH` | L2 | 默认 `/lib/ld-xarch.so.1` |
| `-soname NAME`、`-rpath DIR` | L2 | |
| `--export-dynamic` | L2 | |
| `--build-id` | 可选 | |
| `--no-undefined`、`--fatal-warnings` | L1 | |
| `-m elf64xarch` | L0 | v1 唯一 emulation |
| `-v`、`--version` | L1 | |

### 4.2 链接脚本子集

| 类别 | 必须支持（级别） |
|---|---|
| 顶层 | `ENTRY`、`OUTPUT_FORMAT`、`OUTPUT_ARCH`、`SEARCH_DIR`、`INPUT`、`GROUP`、`STARTUP`、`EXTERN`（L0） |
| 内存 | `MEMORY { ... }`、region 属性 `r/w/x/a/i/l`（L1） |
| 段 | `SECTIONS { ... }`、输出段地址、`AT`、`ALIGN`、`SUBALIGN`、`>region`、`KEEP`（L0/L1） |
| 段 | 输入段通配 `*(.text*)`、`*(.data*)`（L0） |
| 符号 | `. = .`、`PROVIDE`、`PROVIDE_HIDDEN`、`ASSERT`、`INCLUDE`（L1） |
| 表达式 | `SIZEOF()`、`ADDR()`、`LOADADDR()`、`ALIGN()`、算术/比较（L1） |
| 其它 | `PHDRS`（L2）、`VERSION` 脚本（可选 L3） |

### 4.3 动态链接子集

| 项 | 级别 | 说明 |
|---|---|---|
| PLT / GOT | L2 | `R_XARCH_JUMP_SLOT`、`R_XARCH_GLOB_DAT` |
| `DT_NEEDED`、`DT_SONAME`、`DT_RPATH`/`DT_RUNPATH` | L2 | |
| `DT_RELA`、`DT_RELASZ`、`DT_JMPREL`、`DT_PLTREL`、`DT_PLTGOT` | L2 | |
| `DT_INIT`/`DT_FINI`、`DT_INIT_ARRAY`/`DT_FINI_ARRAY` | L2 | |
| `DT_HASH` / `DT_GNU_HASH` | L2 | 至少一种，默认 GNU |
| TLS：local-exec / initial-exec / general-dynamic | L2 | local-dynamic 可选 |
| `DT_VERNEED` / `DT_VERSYM` 符号版本 | 可选 L3 | 命名空间 `LIBC_1.0`，不提供 `GLIBC_*` |
| RELRO、BIND_NOW | L2 | |

### 4.4 退出码

同 §2.2。

---

## 5. 其它 binutils

| 工具 | 必须支持的参数（级别） |
|---|---|
| `ar` | `r`、`c`、`s`、`x`、`t`、`d`、`q`、`p`、`m`；`-D` 确定性（L1） |
| `ranlib` | `-D`、`-t`（L1） |
| `nm` | `-a`、`-g`、`-u`、`-D`、`-C`、`-S`、`--defined-only`、`-n`、`-p`、`--size-sort`（L1） |
| `objdump` | `-d`、`-D`、`-t`、`-T`、`-r`、`-R`、`-h`、`-s`、`-j`、`-M xarch`、`-S`、`-l`、`-W`、`-f`、`-p`（L1） |
| `objcopy` | `-O`、`-I`、`-j`、`-R`、`--only-section`、`--remove-section`、`--strip-all`、`--strip-debug`、`--strip-unneeded`、`--set-section-flags`、`--rename-section`、`--add-section`、`--dump-section`（L1） |
| `readelf` | `-a`、`-h`、`-l`、`-S`、`-s`、`-r`、`-d`、`-n`、`-x`、`-p`、`-W`、`-V`（L1） |
| `strip` | `-s`、`-g`、`-o`、`-R`（L1） |
| `size` | 默认、`-A`、`-B`、`-x`（L1） |
| `strings` | `-a`、`-n`（L1） |
| `addr2line` | `-e`、`-f`、`-C`、`-i`（L1） |
| `c++filt` | 恒等（仅 C）（可选） |
| `elfedit` | 可选 |

---

## 6. libc 兼容矩阵

### 6.1 头文件

| 头文件 | 最低级别 | 说明 |
|---|---|---|
| `stddef.h`、`stdint.h`、`stdarg.h`、`stdbool.h`、`float.h`、`limits.h`、`stdalign.h`、`stdnoreturn.h` | L0 | 编译器提供，`-ffreestanding` 下也可用 |
| `assert.h`、`ctype.h`、`errno.h`、`inttypes.h`、`locale.h`、`math.h`、`setjmp.h`、`signal.h`、`stdio.h`、`stdlib.h`、`string.h`、`time.h`、`wchar.h`、`wctype.h` | L1 | `locale.h`/`wchar.h`/`wctype.h` 仅 C locale + 最小子集 |
| `unistd.h`、`fcntl.h`、`sys/stat.h`、`sys/types.h`、`sys/mman.h`、`sys/wait.h`、`sys/time.h`、`dirent.h`、`poll.h`、`dlfcn.h`、`termios.h`、`sys/ioctl.h`、`pwd.h`、`grp.h`、`sys/utsname.h`、`fnmatch.h`、`getopt.h`、`libgen.h` | L2 | POSIX 子集 |
| `glob.h`、`spawn.h`、`sys/socket.h`、`netinet/in.h`、`arpa/inet.h`、`sys/select.h`、`pthread.h`、`semaphore.h`、`stdatomic.h`、`threads.h`、`iconv.h`、`uchar.h` | 可选 / L3 | 按需 |

### 6.2 符号子集

以下为**最低集**；未列出的符号不保证存在。

**`string.h` / `strings.h`**
- L1：`memcpy memmove memset memcmp memchr strlen strnlen strcpy strncpy strcat strncat strcmp strncmp strchr strrchr strstr strdup strndup strerror strtok strspn strcspn strpbrk stpcpy stpncpy`
- L2：`strtok_r strsep strcasecmp strncasecmp memccpy mempcpy strcoll strxfrm`

**`stdlib.h`**
- L1：`malloc calloc realloc free aligned_alloc exit _Exit abort atexit at_quick_exit quick_exit atoi atol atoll strtol strtoul strtoll strtoull strtod strtof strtold qsort bsearch abs labs llabs div ldiv lldiv getenv rand srand`
- L2：`posix_memalign realpath mkstemp mkdtemp putenv setenv unsetenv system`
- L3：`random srandom drand48` 族、`mbstowcs wcstombs`

**`stdio.h`**
- L1：`printf fprintf sprintf snprintf vprintf vfprintf vsprintf vsnprintf puts fputs putchar fputc getchar fgetc fopen fclose fread fwrite fseek ftell rewind fflush feof ferror clearerr perror remove rename setvbuf setbuf tmpfile`；对象 `stdin stdout stderr`；宏 `EOF SEEK_SET SEEK_CUR SEEK_END`
- L2：`fdopen fileno fseeko ftello fgetpos fsetpos ungetc getline getdelim popen pclose dprintf vdprintf`
- L3：宽字符 stdio（`fwprintf` 等）、`freopen`

**`ctype.h`**（L1，C locale）
`isalpha isdigit isalnum isspace isblank isupper islower isxdigit ispunct isprint iscntrl isgraph tolower toupper`

**`math.h` / `libm`**
- L1：`fabs fabsf floor floorf ceil ceilf trunc truncf round roundf sqrt sqrtf fmin fminf fmax fmaxf fmod fmodf copysign copysignf`；宏 `isnan isinf isfinite signbit fpclassify INFINITY NAN HUGE_VAL`
- L2：`sin cos tan asin acos atan atan2 sinh cosh tanh exp exp2 log log2 log10 pow powf ldexp frexp modf hypot cbrt erf erfc tgamma lgamma fma nan`
- L3：`long double` 变体、复数函数

**`setjmp.h`**：L1 `setjmp longjmp jmp_buf`；L2 `sigsetjmp siglongjmp sigjmp_buf`

**`signal.h`**
- L1：`signal raise`；`SIGABRT SIGFPE SIGILL SIGINT SIGSEGV SIGTERM SIG_DFL SIG_IGN sig_atomic_t`
- L2：`sigaction sigprocmask kill sigemptyset sigfillset sigaddset sigdelset sigismember`；`SIGCHLD SIGPIPE SIGALRM`

**`time.h`**
- L1：`time clock difftime mktime localtime gmtime strftime`；`CLOCKS_PER_SEC time_t clock_t struct tm`
- L2：`clock_gettime nanosleep gettimeofday`（后者在 `sys/time.h`）
- L3：`localtime_r gmtime_r tzset strptime`

**`errno.h`**：L1 `errno` + 常用 `E*` + `strerror`；L3 errno 线程局部

**`assert.h`**：L1 `assert static_assert NDEBUG`

**`stdarg.h`**：L1 `va_list va_start va_arg va_end va_copy`

**`stddef.h`**：L1 `size_t ptrdiff_t wchar_t NULL offsetof max_align_t`

**`stdint.h` / `inttypes.h`**：L1 定宽整数、`INT*_MIN/MAX`、`UINT*_MAX`、`PRId64` 等格式宏

**`locale.h`**：L1 `setlocale(LC_ALL,"C")`、`localeconv`（最小）；L3 完整

**`wchar.h` / `wctype.h`**：L1 仅类型与 `WEOF`；L3 转换与宽字符 I/O

### 6.3 POSIX 符号（L2）

- `unistd.h`：`read write close lseek _exit fork execve execvp execl execlp pipe dup dup2 access unlink rmdir chdir getcwd getpid getppid getuid geteuid getgid getegid isatty sleep usleep sysconf gethostname sbrk brk`
- `fcntl.h`：`open creat fcntl`；`O_*`、`F_*`
- `sys/stat.h`：`stat fstat lstat mkdir chmod umask`；`struct stat`、`S_IS*`
- `sys/types.h`：`ssize_t off_t pid_t uid_t gid_t mode_t dev_t ino_t nlink_t blksize_t blkcnt_t`
- `sys/mman.h`：`mmap munmap mprotect msync`；`MAP_* PROT_*`
- `sys/wait.h`：`wait waitpid`；`WIFEXITED` 等
- `dirent.h`：`opendir readdir closedir rewinddir telldir seekdir`；`struct dirent`、`DT_*`
- `poll.h`：`poll`；`struct pollfd`
- `dlfcn.h`：`dlopen dlsym dlclose dlerror`；`RTLD_*`
- `termios.h` / `sys/ioctl.h`：`tcgetattr tcsetattr cfmakeraw ioctl`
- `pwd.h` / `grp.h`：`getpwuid getpwnam getgrgid getgrnam`（最小）
- `sys/utsname.h`：`uname`
- `getopt.h`：`getopt getopt_long optarg optind opterr optopt`
- `fnmatch.h`：`fnmatch`
- `libgen.h`：`basename dirname`

### 6.4 启动文件、库与动态加载器

| 产物 | 级别 | 说明 |
|---|---|---|
| `crt1.o` / `Scrt1.o` | L1/L2 | 静态 / PIE 启动（本项目 `Scrt1.o` 同时用于二者） |
| `crti.o`、`crtn.o` | L1 | `.init`/`.fini` 框架 |
| `crtbegin.o`/`crtbeginS.o`、`crtend.o`/`crtendS.o` | L1 | 构造/析构数组；本项目提供 `crtbeginS.o`/`crtendS.o` |
| `libc.a` | L1 | 静态 libc |
| `libm.a` | L1 | 静态 libm |
| `libc.so.6` | L2 | 共享 libc（soname 沿用 `libc.so.6` 便于熟悉） |
| `libm.so.6` | L2 | 共享 libm |
| `ld-xarch.so.1` | L2 | 动态加载器，安装到 `/lib` |
| `libdl.so.2` / `libpthread.so.0` | 可选 | 可合并进 libc（现代做法） |
| `libgcc.a` | L1 | 运行时辅助：`__divdi3 __udivdi3 __moddi3 __umoddi3 __muldi3 __ashldi3 __lshrdi3 __ashrdi3 __floatdidf __fixdfdi __addtf3`（binary128 软浮点）等 |

### 6.5 libc ABI 细节

| 项 | 约定 |
|---|---|
| `FILE` | 不透明指针（`typedef struct __xarch_FILE FILE`） |
| `errno` | 宏展开为 `(*__errno_location())`；L3 起线程局部 |
| `off_t` / `time_t` | 64 位 |
| `struct stat` | xarch 专有布局，在头文件中固定并文档化 |
| `va_list` | 8 字节，按 `void *` 实现 |
| `jmp_buf` | 大小/对齐在 `<setjmp.h>` 固定 |
| 符号版本 | 命名空间 `LIBC_1.0`；不提供 `GLIBC_2.x` 兼容符号 |
| 哈希风格 | 默认 `--hash-style=gnu` |
| PIE / RELRO | L2 默认 PIE + full RELRO |
| 栈对齐 | 16 字节 |
| `__libc_start_main` | 已实现（`runtime/libc.c`），7 参数签名与 glibc 对齐，便于第三方 `crt1.o` 迁移 |
| 栈保护 | `__stack_chk_guard` / `__stack_chk_fail` 可选（L2） |

### 6.6 当前 runtime 实现状态（原型）

参考 glibc/gcc 的接口形态，`runtime/libc.c` + `runtime/libminic.s` 已实现：

| 类别 | 已实现 |
|---|---|
| 头文件 | `stddef stdint stdbool limits inttypes stdarg stdio stdlib string strings ctype errno assert unistd fcntl` |
| string | `memcpy memmove memset memcmp memchr mempcpy strlen strnlen strcpy strncpy stpcpy stpncpy strcat strncat strcmp strncmp strchr strrchr strstr strdup strndup strspn strcspn strpbrk strcasecmp strncasecmp strerror` |
| stdlib | `malloc calloc realloc aligned_alloc free atoi atol atoll strtol strtoul strtoll strtoull abs labs llabs getenv rand srand abort _Exit atexit exit` |
| ctype | `isalpha isdigit isalnum isspace isblank isupper islower isxdigit ispunct isprint iscntrl isgraph tolower toupper` |
| stdio | `printf fprintf dprintf vprintf vfprintf vdprintf sprintf snprintf vsprintf vsnprintf puts fputs putchar fputc getchar fgetc fgets fopen fclose fread fwrite fseek ftell rewind fflush feof ferror clearerr setvbuf setbuf perror remove rename`；`stdin/stdout/stderr`、`EOF`、`SEEK_*` |
| errno | `errno`、`__errno_location`、常用 `E*`、`strerror` |
| unistd / 文件 | `read write close lseek openat unlinkat renameat access chdir getcwd getpid getppid exit _exit`（由 `xarch-sim` 提供宿主文件支持） |
| 启动 | `Scrt1.o` 的 `_start` 调用 `__libc_start_main`；由其设置 `environ`/标准流、运行构造函数、调用 `main`，并通过 `exit()` 执行 `atexit` 处理器与 `.fini_array` |
| DWARF | `xarch-cc1 -g` 生成 DWARF v5 `.debug_info/.debug_abbrev/.debug_str/.debug_line`（CU、基础/指针/数组/结构/联合类型、形参/局部变量、行表）；`xarch-as` 支持 `.uleb128/.sleb128`、调试节与同节符号差；`xarch-ld` 合并并重定位；`xarch-readelf --debug-dump=info\|abbrev\|line\|str`；`xarch-objdump -g` 显示行表 |
| 动态加载 | 已支持单共享对象预绑定与 `dlopen/dlsym` |

尚未实现（后续可补）：`setjmp/longjmp`、`signal`、`time`、`math`/`libm`、`locale`、宽字符、`qsort/bsearch`、`pthread`、TLS。DWARF 已覆盖 v5 的编译单元、核心类型、变量/形参与行表；尚无 `.debug_rnglists`/`.debug_loclists`、宏信息、split DWARF 与 type unit。

---

## 7. 目标文件与 ABI

直接引用 `spec/xarch-isa.md`：

- `e_machine = EM_XARCH`（占位 `0x0A52`）、`e_flags` 编码 profile/ABI/ISA 版本。
- 重定位编号镜像 RISC-V；动态重定位使用 `R_XARCH_COPY(4)`、`R_XARCH_GLOB_DAT(6)`、`R_XARCH_RELATIVE(3)`、`R_XARCH_JUMP_SLOT(5)`、`R_XARCH_TLS_*`。
- TLS 模型：local-exec、initial-exec、general-dynamic（local-dynamic 可选）。
- 异常/展开：C 语言仅需 DWARF `.eh_frame` + `_Unwind_*`（libgcc 等价物）；不支持 C++ 异常。
- 调试信息：DWARF 5 最低；`.debug_line` 的地址必须指向指令前缀首字节。
- 因子语义、CSR 与检查流程见 `spec/factor-policy.md`。

---

## 8. 分级验收与测试

| 级别 | 必测项 | 通过标准 |
|---|---|---|
| L0 | 黄金字节测试（ISA 规范 §6 示例）、裸机 hello、P1-RV/P0-NOP 差分 | 字节完全匹配；hello 在 qemu 输出正确 |
| L1 | 汇编/反汇编往返、`as`/`ld` 黄金测试、c-testsuite 子集、coreutils 子集静态运行、libm 基础 | 全绿；无未定义符号 |
| L2 | 动态 hello、bash、coreutils 动态、dlopen/dlsym、TLS IE/GD、RELRO/PIE | 全绿；`readelf -d` 正确 |
| L3 | 自举（工具链编译自身）、pthread、TLS、locale/宽字符子集 | 自举产物可再次编译自身 |

**差分测试（贯穿所有级别）**：

1. 同一 C 源分别构建 `P1-RV`、`P0-NOP`、`P0-ZERO`。
2. `P1-RV` 与 `P0-NOP` 在 stock `qemu-riscv64` 上行为一致。
3. `P0-ZERO` 在 `qemu-xarch` 上行为一致。
4. 用本机已装的 `riscv64-linux-gnu-gcc 14.2.0` 作为 `P1-RV` 的 oracle。

**对象级测试**：

- `as → objdump -d → as` 逐字节一致。
- 随机指令序列校验：首地址偶数、长度 ∈ {4,6}、分支目标指向指令首字节。
- 混合 profile 链接 MUST 失败并给出明确诊断。

---

## 9. 非目标

- GCC 插件、LTO、OpenMP、sanitizer、`-fprofile-*`、完整优化器质量。
- glibc 全量：NSS、完整 locale、iconv、gettext、resolv、crypt、完整 pthread 取消语义、`GLIBC_*` 历史符号。
- C++ / libstdc++ / g++、Fortran、Go、D、Ada。
- 非 ELF 目标（PE/COFF、Mach-O）、大端。
- 与 stock RISC-V 产物的二进制兼容（`e_machine` 与前缀不同）。
- bug-for-bug 兼容。

---

## 10. 扩展演进规划

| 编号 | 主题 | 规划取向 |
|---|---|---|
| C1 | `long double` 默认 128 还是 64 | 默认 128（ABI 保真），`-mlong-double=64` 供极简构建 |
| C2 | soname 与符号版本命名 | `libc.so.6` + `LIBC_1.0` |
| C3 | wchar/locale 的 v1 范围 | L1 仅 C locale；L3 再扩 |
| C4 | atomics/threads 时间点 | L3 |
| C5 | 是否支持 `__int128` | L2 可选 |
| C6 | 是否默认 PIE | L2 起默认 PIE |
| C7 | `e_machine` 正式值 | 当前采用私有值 `0x0A52` |
| C8 | 是否提供 `-mgnu-compat` 的 `__GNUC__` | 提供，保守取值 `4.0` |
