# xarch ISA & ABI 规范

- 版本：v0.7
- 状态：基线规范
- 适用范围：xarch 指令编码、因子前缀语义、ELF/ABI 约定、汇编语法、工具链可观测契约

> 本规范是“从零实现”路线的基础。工具链本身以标准 C17 实现，
> 但规范与实现语言无关：任何能产出符合本规范的机器码/目标文件的实现都视为合规。

---

## 1. 术语与约定

- **指令（instruction）**：一条完整的 xarch 指令 = `[16-bit 因子前缀 F][标准 RISC-V 指令 I]`。
- **I**：位级完全等同于 RISC-V 标准指令，可能是 16 位（RVC）或 32 位。**不做任何改动。**
- **F**：16 位安全因子前缀，见 §3。
- **指令首地址**：前缀 F 的第一个字节地址。标签、重定位、CFI、DWARF 行表均以此为基准。
- **PC**：按字节寻址（与 RISC-V 一致）。
- 字节序：小端（little-endian）。
- 关键字 MUST / MUST NOT / SHOULD 按 RFC 2119 解释。

---

## 2. 指令流与长度编码

### 2.1 总长度

xarch 指令为**变长**，总长度为 4 或 6 字节：

```
+----------------+----------------------------------+
| F (16 bit)     | I (16 bit RVC 或 32 bit 标准)     |
+----------------+----------------------------------+
  2 字节            2 字节或 4 字节
```

I 的长度由 I 的第一个半字（halfword）的 `bits[1:0]` 决定（与 RISC-V 一致）：

| I 的首半字 bits[1:0] | I 长度 | xarch 总长 | 下一条指令步进 |
|---|---|---|---|
| `11` | 4 字节 | 6 字节 | +6 |
| `00` / `01` / `10` | 2 字节 | 4 字节 | +4 |

> 因为长度恒为偶数，只要第一条指令首地址为偶数，后续所有指令首地址都是偶数，满足“分支目标按 2 字节对齐”。

### 2.2 编码 profile

同一条 xarch 源码可以有三种落盘形态，由编译选项选择：

| Profile | 前缀字节 | 无因子 F=0 的线缆值 | 可在 stock RISC-V 上运行 |
|---|---|---|---|
| **P0-NOP**（默认） | 每条指令都有 | `0x0001`（= `c.nop`） | 是（所有因子必须为 0） |
| **P0-ZERO** | 每条指令都有 | `0x0000` | 否（`0x0000` 是 RISC-V 永久非法指令） |
| **P1-RV** | 无前缀，纯 RISC-V | 不适用 | 是 |

- P0-NOP 是默认 profile：`0x0001` 在标准 RISC-V 上解码为 `c.nop`，随后正常执行 I，因此“无因子”二进制可直接在 spike/qemu-riscv 上跑。
- P0-ZERO 仅用于 xarch 感知的硬件/模拟器；`0x0000` 会被标准核 trap。
- P1-RV 完全不写前缀字节，用于纯 RISC-V 基线、与 stock 工具链做差分对照。

profile 记录在 ELF `e_flags`（§7.2），链接器 MUST 拒绝混合不同 profile 的输入。

---

## 3. 16 位因子前缀（F）

### 3.1 逻辑值与线缆编码

设逻辑因子值为 `F ∈ [0, 0xFFFF]`。写入内存时的线缆值 `W` 由 profile 决定：

| 逻辑 F | P0-NOP 的 W | P0-ZERO 的 W |
|---|---|---|
| `0x0000`（无因子） | `0x0001` | `0x0000` |
| `0x0001` | 保留（不得作为真实因子） | **非法**（组装期报错） |
| `0x0002 – 0xFFFF` | `= F` | `= F` |

规则：

1. `F = 0x0000` 表示“无额外因子”，硬件 MUST 视为 no-op。
2. `F = 0x0001` 是保留值：在 P0-NOP 中它就是“无因子”的线缆编码；在 P0-ZERO 中不得使用。
3. 真实因子的 `F` MUST NOT 为 `0x0000`（无因子）或 `0x0001`（保留）。其余 `0x0002–0xFFFF` 均为合法线缆值；其中 `KIND=1..7` 按 §3.3 的结构化语义解释，`KIND=0` 的其余值为**实现定义/不透明因子**，硬件 MUST NOT 仅因 `KIND=0` 而报非法因子。
4. 汇编器 MUST 对 `0x0001` 报错，而不是静默截断。

### 3.2 为什么用 `0x0001` 做兼容编码

- RISC-V 规定全零半字 `0x0000` 为**永久非法指令**，标准核会 trap，不能当 NOP。
- `0x0001` 是 `c.nop`（`addi x0, x0, 0` 的压缩形式），标准核执行后前进 2 字节，正好落在 I 的起始处。
- 因此 P0-NOP 下的“无因子”程序是**标准 RISC-V 的合法超集**：额外多出若干 `c.nop`，语义不变。

### 3.3 因子字段布局（建议）

```
 15 14 13 | 12 11 10 9 8 | 7 6 5 4 3 2 1 0
+----------+--------------+-----------------+
|   KIND   |      ID      |     PAYLOAD     |
+----------+--------------+-----------------+
   3 bit        5 bit            8 bit
```

| 字段 | 位 | 含义 |
|---|---|---|
| KIND | [15:13] | 因子类别，0 保留给“无因子” |
| ID | [12:8] | 标签/密钥/域编号，0–31 |
| PAYLOAD | [7:0] | 类别相关载荷 |

KIND 取值：

| KIND | 名称 | 语义（建议） |
|---|---|---|
| 0 | NONE / OPAQUE | `F=0` 为无因子；`F=0x0002–0x1FFF` 为实现定义的不透明因子，硬件不得据此报非法 |
| 1 | MEMTAG | 内存标签/颜色，硬件对照内存标签表校验 |
| 2 | CFI | 控制流标签，对照目标基本块标签 |
| 3 | KEY | 加密密钥 epoch / 密钥槽 |
| 4 | PRIV | 特权域 / 沙箱 token |
| 5 | AUTH | 指针认证索引 |
| 6 | — | 保留 |
| 7 | — | 保留 |

> 这 16 位是“标签/索引”，不是 MAC。真正的完整性校验由硬件结合密钥/策略表完成。
> 当前基线实现中工具链对安全因子前缀按位透传。
> `KIND=0` 且 `F!=0` 的不透明因子由平台约定解释；基线实现 SHOULD 视为 no-op 并保留原值，
> 以便用户自定义语义（例如 `fac(0x12)`）。

### 3.4 硬件策略（参考模型）

- 无因子（F=0）→ 不做任何检查。
- 有因子 → 按 KIND 查询对应 CSR / 策略表，例如 `xmemtag_base/size`、`xcfi_label`、`xkey_epoch`、`xpriv_token`。
- 不匹配 → 触发自定义异常 `xarch_factor_fault`（mcause 使用平台分配的 custom 区间）。
- 策略未启用时，SHOULD 将因子视为 no-op，便于渐进部署。

---

## 4. PC、对齐与分支

1. PC 按字节计；RISC-V 原生分支/跳转编码不变，立即数以 **2 字节**为单位。
2. 所有指令首地址 MUST 为偶数。
3. 分支/跳转目标 MUST 为偶数，且 MUST 指向某条指令的**前缀首字节**（不得指向 I 的中间，也不得指向另一条指令内部）。链接器 SHOULD 在可判定时报错。
4. 允许一条 6 字节指令跨越 4 字节边界。若某硬件取指器不支持跨界，可使用 `.option xarch_nocross`：汇编器在前缀前插入 `c.nop` 填充，使整条指令不跨 4 字节边界。
5. `%pcrel_hi/lo` 等 PC 相对重定位以指令首字节为基准，语义与 RISC-V 一致。

---

## 5. 汇编语法

### 5.1 前缀写法

```asm
fac(0x0012) addi a0, a1, 1      # 显式因子；等价于 W=0x0012（两种 profile 相同）
fac(0)      addi a0, a1, 1      # 无因子；P0-NOP 写 0x0001，P0-ZERO 写 0x0000
fac(none)   addi a0, a1, 1      # 同上，可读写法
addi a0, a1, 1                  # 省略前缀 => 使用当前默认因子
```

- `fac(0)` 与 `fac(none)` 完全等价；线缆值由当前 profile 决定。
- 省略 `fac()` 时使用 `.factor` 设置的当前默认因子（初始值来自命令行
  `--factor-default`，项目默认 **`0x0012`**）。
- `fac()` 只允许出现在可执行节（`.text/.init/.fini`）并必须紧跟一条指令；
  数据节中的 `.word/.byte` 不接受前缀。
- 显式 `fac(0x0001)` 是保留值线缆编码，汇编器 MUST 拒绝。
- 本项目约定：所有手写汇编、CRT/运行时以及 `xarch-cc1` 生成的汇编，
  对每条指令显式写 `fac(0x0012)`（等价于 `W=0x0012`）；`-mfactor=none`
  时写 `fac(0)`。

### 5.2 默认因子

```asm
.factor 0x2008        # 后续指令默认使用该因子（KIND=1 MEMTAG, ID=0, PAYLOAD=8）
.factor none          # 恢复无因子
.factor default       # 恢复命令行 --factor-default（项目默认 0x0012）
```

### 5.3 profile / 编码控制

```asm
.option xarch_prefix_nop     # 无因子线缆编码 = 0x0001（默认）
.option xarch_prefix_zero    # 无因子线缆编码 = 0x0000
.option xarch_no_prefix      # 不发射前缀（P1-RV），仅限整段一致时使用
.option xarch_nocross        # 禁止指令跨 4 字节边界
.option rvc                   # 允许压缩指令（默认）
.option norvc                 # 禁止压缩指令
```

### 5.4 约束

- 前缀 MUST 只出现在可执行段（`SHF_EXECINSTR`）。数据段中的 `.word`/`.byte` 不加前缀。
- 伪指令（`nop`、`li`、`ret` 等）展开后，每条展开的指令各带一条前缀。
- `nop` 填充 MUST 展开为 `[F][c.nop]`（P0）或 `[c.nop]`（P1）。
- 内联汇编（C 源中的 `asm()`）由编译器原样透传，由汇编器统一补前缀。

---

## 6. 编码表与示例

### 6.1 前缀线缆值速查

| 场景 | P0-NOP 字节 | P0-ZERO 字节 |
|---|---|---|
| 无因子 | `01 00` | `00 00` |
| `fac(0x0012)` | `12 00` | `12 00` |
| `fac(0x2008)` | `08 20` | `08 20` |

### 6.2 RISC-V 指令复用

I 部分与 RISC-V 规范位级一致，因此：

- 可直接复用 RISC-V 的指令编码表、伪指令展开规则、ABI。
- 现有 RISC-V 反汇编器剥离前缀后即可反汇编 I。
- 允许 RVC 压缩指令，I 的首半字决定其长度。

### 6.3 示例 1：`fac(0x0012) addi a0,a1,1`

```
I  = addi a0, a1, 1
   = imm=0x001, rs1=x11, funct3=000, rd=x10, opcode=0x13
   = 0x00158513
F  = 0x0012
W  = 0x0012 0x00158513
LE 字节流：12 00 13 85 15 00      （6 字节）
```

### 6.4 示例 2：无因子在两种 profile 下

```
fac(0) addi a0,a1,1
P0-NOP : 01 00 13 85 15 00     # 标准核：c.nop ; addi a0,a1,1
P0-ZERO: 00 00 13 85 15 00     # 标准核：illegal instruction（需 xarch 硬件）
```

### 6.5 示例 3：压缩指令

```
fac(0x2008) c.addi a0, 1
I  = c.addi a0,1 = 0x0505      （16 位 RVC）
W  = 0x2008 0x0505
LE 字节流：08 20 05 05          （4 字节）
```

### 6.6 示例 4：一段函数

基线汇编器中 `ret` 伪指令固定展开为 32 位 `jalr x0, 0(ra)`（`0x00008067`，总长 6 字节），不受 RVC 选项影响；如需 4 字节压缩返回可显式书写 `c.jr ra`。

```asm
func:
    fac(0x2008) addi a0, a1, 1
    fac(0)      ret
```

P0-NOP 字节流：

```
08 20 13 85 15 00      # fac(0x2008) addi a0,a1,1
01 00 67 80 00 00      # fac(0) ret -> jalr x0, 0(ra)
```

地址布局（假设 `func = 0x1000`）：

| 指令 | 首地址 | 长度 |
|---|---|---|
| addi | 0x1000 | 6 |
| ret | 0x1006 | 6 |

若将第二条显式写为 `fac(0) c.jr ra`，则字节流为 `01 00 82 80`（4 字节），地址布局中 `ret` 长度为 4。

### 6.7 长度判定伪代码

```c
/* 返回整条 xarch 指令的总长度（4 或 6），p 指向前缀首字节 */
static size_t xarch_insn_len(const uint8_t *p) {
    uint16_t i_first = (uint16_t)p[2] | ((uint16_t)p[3] << 8);
    return ((i_first & 0x3) == 0x3) ? 6u : 4u;
}
```

---

## 7. ELF 约定

### 7.1 机器类型

| 字段 | 值 | 说明 |
|---|---|---|
| `EI_CLASS` | ELFCLASS64 / ELFCLASS32 | 与 ABI 对应 |
| `EI_DATA` | ELFDATA2LSB | 小端 |
| `e_machine` | `EM_XARCH = 0x0A52`（占位） | **上线前必须注册**；调试期可临时借用 `EM_RISCV(243)` 以复用 gdb |
| `e_type` | ET_REL/EXEC/DYN | 常规 |

### 7.2 `e_flags`

| 位 | 名称 | 含义 |
|---|---|---|
| 0 | `EF_XARCH_PREFIX_ZERO` | 0 = P0-NOP；1 = P0-ZERO |
| 1 | `EF_XARCH_NO_PREFIX` | 1 = P1-RV（无前缀字节） |
| [3:2] | `EF_XARCH_ABI` | 0=ILP32, 1=LP64, 2=ILP32D, 3=LP64D |
| [7:4] | `EF_XARCH_ISA` | ISA 版本，0 = v1.0 |
| [15:8] | 保留 | 必须为 0 |

`EF_XARCH_PREFIX_ZERO` 与 `EF_XARCH_NO_PREFIX` 不得同时为 1。

### 7.3 段与对齐

- 可执行段 `sh_addralign >= 2`。
- 函数入口 SHOULD 4 字节对齐。
- `.note.xarch` 记录 ISA 字符串与 profile，例如 `"xarch1p0,p0-nop,lp64d"`。
  实现采用标准 ELF note 布局：`namesz=6, name="xarch\0"`，
  `type=NT_XARCH_ABI(1)`，`desc` 为可读字符串
  `"xarch ABI 1.0; profile=P0-NOP; abi=lp64d; factor=16-bit; e_flags=0x0"`。
  该节随 `.text` 放入第一个 `PT_LOAD`，并由 `PT_NOTE` 程序头指向。
- 链接器默认发射 `PT_PHDR`（描述程序头表自身，紧随 ELF 头）与
  `PT_GNU_STACK`（RW，非可执行栈）：
  `-z noexecstack` / `--gnu-stack` 强制 RW，`-z execstack` 置 RWX，
  `--no-gnu-stack` 完全不发射；`--no-phdr` 关闭 `PT_PHDR`。
  `--no-note` 关闭 `.note.xarch` 与 `PT_NOTE`。
- `xarch-readelf -n` 解析 `SHT_NOTE`（无 note 节时回退到 `PT_NOTE`），
  对 `owner="xarch", type=1` 按字符串打印 ABI 描述。

### 7.4 重定位

重定位编号镜像 RISC-V 的数值，便于移植与调试；正式实现可整体重编号，但 MUST 在 `include/elf/xarch.h` 中固定。

| 名称 | 值 | 用途 |
|---|---|---|
| `R_XARCH_NONE` | 0 | — |
| `R_XARCH_32` | 1 | 32 位绝对地址 |
| `R_XARCH_64` | 2 | 64 位绝对地址 |
| `R_XARCH_RELATIVE` | 3 | 基址相对 |
| `R_XARCH_COPY` | 4 | 动态拷贝 |
| `R_XARCH_JUMP_SLOT` | 5 | PLT |
| `R_XARCH_GLOB_DAT` | 6 | 全局数据 |
| `R_XARCH_TLS_DTPMOD64` | 7 | TLS |
| `R_XARCH_TLS_DTPREL64` | 9 | TLS |
| `R_XARCH_TLS_TPREL64` | 11 | TLS |
| `R_XARCH_BRANCH` | 16 | 条件分支 |
| `R_XARCH_JAL` | 17 | JAL |
| `R_XARCH_CALL` | 18 | AUIPC+JALR 调用对 |
| `R_XARCH_CALL_PLT` | 19 | PLT 调用对 |
| `R_XARCH_GOT_HI20` | 20 | GOT |
| `R_XARCH_PCREL_HI20` | 23 | PC 相对高 20 位 |
| `R_XARCH_PCREL_LO12_I` | 24 | PC 相对低 12 位（I 型） |
| `R_XARCH_PCREL_LO12_S` | 25 | PC 相对低 12 位（S 型） |
| `R_XARCH_HI20` | 26 | 绝对高 20 位 |
| `R_XARCH_LO12_I` | 27 | 绝对低 12 位（I 型） |
| `R_XARCH_LO12_S` | 28 | 绝对低 12 位（S 型） |
| `R_XARCH_ALIGN` | 43 | 对齐填充 |
| `R_XARCH_RVC_BRANCH` | 44 | 压缩条件分支 |
| `R_XARCH_RVC_JUMP` | 45 | 压缩跳转 |
| `R_XARCH_RELAX` | 51 | 松弛标记（本阶段默认不实现） |

注意：

- 所有以指令为载体的重定位，其 `r_offset` 指向**前缀首字节**。
- `R_XARCH_CALL/BRANCH/JAL` 的立即数以 2 字节为单位，与 RISC-V 相同；由于变长编码步进为 4/6（均为偶数），无需额外调整。
- 实现链接器松弛时，MUST 重新计算 `R_XARCH_ALIGN` 的填充，不能沿用 RISC-V 的 4 字节假设。

### 7.5 启动对象（CRT）

链接器识别并聚合 `.init/.fini`（可执行）与 `.init_array/.fini_array`
（RW，函数指针数组），并按输入顺序保证 `.init`/`.fini` 跨对象**连续**，
从而允许一个函数（如 `_init`）由多个目标文件拼接而成。
链接器合成 `__init_array_start/__init_array_end` 与
`__fini_array_start/__fini_array_end` 四个边界符号。

| 文件 | 约定内容 |
|---|---|
| `Scrt1.o` | `_start`：保存 `argc/argv/envp` → 调用 `_init` → 调用 `main` → 调用 `_fini` → `exit(main)` |
| `crti.o` | `.init` 中 `_init` 序言、`.fini` 中 `_fini` 序言（保存 `ra/s0`） |
| `crtbeginS.o` | `.init`/`.fini` 中遍历 init/fini array 的循环；数组项 `frame_dummy` / `__do_global_dtors_aux`；定义 `__dso_handle` |
| `crtendS.o` | `__FRAME_END__` 与 `__xarch_crt_end` 标记 |
| `crtn.o` | `.init`/`.fini` 尾部（恢复 `s0/ra` 并 `ret`） |

`xarch-gcc` 默认按 `Scrt1.o crti.o crtbeginS.o <user objs> <libs> crtendS.o crtn.o`
链接（CRT 源文件按当前 prefix 现场汇编），`-nostartfiles` 可关闭。

### 7.6 DWARF 调试信息

`xarch-cc1 -g`（`xarch-gcc -g` 透传）生成 **DWARF v5**：

| 节 | 内容 |
|---|---|
| `.debug_abbrev` | CU/subprogram/基础类型/指针/数组/结构/联合/成员/形参/变量/子程序类型等缩略表 |
| `.debug_str` | 源文件、producer、comp_dir、函数名、变量名、类型名、成员名 |
| `.debug_info` | v5 CU 头（unit_type=DW_UT_compile）+ `DW_TAG_compile_unit`（name/producer/language/comp_dir/stmt_list/low_pc/high_pc）+ 类型 DIE + 每个函数的 `DW_TAG_subprogram`（含形参/局部变量、`DW_OP_fbreg` 位置） |
| `.debug_line` | v5 行表：address/segment size、目录/文件格式描述、`DW_FORM_string` 路径、`DW_LNE_set_address` + `DW_LNS_copy` |

支持的 DIE/属性包括：`DW_TAG_base_type`（encoding/byte_size）、`pointer_type`、
`array_type`+`subrange_type`（count）、`structure_type`/`union_type`+`member`
（data_member_location）、`subroutine_type`、`formal_parameter`、`variable`。
变量位置使用 `DW_OP_fbreg`（相对 s0），`DW_AT_frame_base = DW_OP_breg8 0`。

- 调试节是**非分配节**（`sh_addr = 0`），不进入 `PT_LOAD`；链接器按节内偏移解析
  `strp` / `stmt_list` 等引用。
- `xarch-as` 支持 `.debug_*`、`.uleb128/.sleb128`、调试节重定位，以及同节符号差
  （`.long end - start`）。
- `xarch-ld` 合并各输入对象的 `.debug_*` 并应用重定位；多个 CU 可连续存放。
- `xarch-readelf --debug-dump=info|abbrev|line|str`（`-w` 等价全部）与
  `xarch-objdump -g` 可查看调试信息；GNU `readelf --debug-dump=info` 亦可直接解析本产物。

当前覆盖 DWARF v5 的核心编译单元/类型/变量/行表；尚未提供 `.debug_rnglists`、
`.debug_loclists`、宏信息、split DWARF 与 type unit。

---

## 8. ABI

### 8.1 基础

- 复用 RISC-V psABI：ILP32 / ILP32D / LP64 / LP64D。
- 寄存器、栈帧、参数传递、结构体布局与 RISC-V 完全一致。
- 小端。

### 8.2 指令语义

- I 的语义即 RISC-V 语义；因子不改变 I 的数据流语义，只增加硬件侧检查。
- 因此同一份 C 代码在 P1-RV、P0-NOP、P0-ZERO 下应产生相同可观测行为（因子全部通过时）。

### 8.3 因子的 ABI 地位

- 因子是**指令局部**属性，不进入函数签名、不占寄存器、不影响调用约定。
- 函数级默认因子只是编译期代码生成属性（如 `__attribute__((xarch_factor(...)))`），跨编译单元不强制一致。
- 若某因子必须跨调用生效，应由运行时通过 CSR/策略表配置，而非依赖 ABI 传递。

### 8.4 变长参数（原型实现）

当前 `xarch-cc1` 采用自洽的简化变长参数约定，**尚不与 RISC-V psABI 的 va_list 互通**：

- 变长函数入口把 `a0`–`a7` 溢出到 64 字节寄存器保存区，每槽 8 字节；
- `va_list` 为 `char *`，`va_start` 指向第一个可变参数槽（=`保存区 + 8*命名参数数`）；
- `va_arg(ap, type)` 按 `type` 宽度加载后前进 8 字节；`va_end` 为空操作；
- 因此一条调用最多 8 个实参（命名 + 可变），超出需先降级为数组/结构体传参；
- `printf` / `vprintf` 已在此约定上实现，支持 `%s %c %d %i %u %x %X %p`、`%%` 与 `%0Nd` 宽度。

后续若要与外部 RISC-V 运行时互通，应改为 psABI 的寄存器保存区 + 栈参数 `va_list` 布局。

---

## 9. 工具链可观测契约

### 9.1 语言基线（已定：C17）

- 实现语言与目标语言均锚定 **C17（ISO/IEC 9899:2018）**。
- 编译器 MUST 接受 `-std=c17`，并定义 `__STDC_VERSION__ = 201710L`；`-std=c11` 作为兼容别名接受。
- 实现自身 MUST 能用 `-std=c17 -pedantic` 编译（自举目标）。
- C17 的可选特性通过特性宏声明（见 `spec/compat-matrix.md` §1.2）。

### 9.2 程序名与参数对齐

目标：同名、同参数、同退出码语义、同标准输入输出约定；不承诺 bug-for-bug 兼容。

| 程序 | 必须对齐的参数（最小集） |
|---|---|
| `gcc` | `-c -S -E -o -I -D -U -O0..3 -g -Wall -std= -march= -mabi= -static -shared -fPIC -nostdlib -Wl,` 及 xarch 专用 `--prefix=nop\|zero\|none -mfactor=0xN\|none -mno-prefix` |
| `as` | `-o -I -march= -mabi= --prefix=nop\|zero\|none -mno-prefix --gdwarf-5` |
| `ld` | `-o -T -e -L -l -r -static -shared --gc-sections -Map` |
| `ar` | `rcs x t` |
| `ranlib` | `-D` |
| `nm` | `-a -g -u -D` |
| `objdump` | `-d -D -t -r -h -s -M xarch` |
| `objcopy` | `-O -I --strip-all --only-section` |
| `readelf` | `-a -h -l -S -s -r -d` |
| `strip` | `-s -g` |

### 9.3 兼容级别

| 级别 | 能力 | 验收 |
|---|---|---|
| L0 | 裸机：`crt0` + 直接 syscall，无 libc | hello 在 qemu 跑通 |
| L1 | 静态链接 + 最小 libc（printf/malloc/string） | coreutils 子集静态跑通 |
| L2 | 动态链接 + `ld.so` | `hello`/`bash` 动态跑通 |
| L3 | 自举 | 用自身工具链编译自身 |

“对齐 GNU” 的承诺按级别递减：L0–L1 只保证参数/产物格式；L2 起保证动态链接行为；L3 才谈“自举等价”。

### 9.4 非目标

- 不实现 GCC 的全部扩展、插件、LTO、完整优化器。
- 不实现 glibc 的全部符号与历史兼容层。
- 不追求与某个具体 GCC/glibc 版本的 bug 级兼容。
- 上述范围以 `spec/compat-matrix.md` 为准。

---

## 10. 一致性测试

### 10.1 汇编/反汇编往返

- 对语料库执行 `as → objdump -d → as`，要求逐字节一致。
- 覆盖：32 位指令、RVC 指令、两种前缀 profile、显式/默认/无因子。

### 10.2 差分测试（关键）

同一 C 源分别构建：

1. `P1-RV`（纯 RISC-V）
2. `P0-NOP`（前缀 0x0001）
3. `P0-ZERO`（前缀 0x0000，需 xarch 模拟器）

要求 1 与 2 在 stock `qemu-riscv64` 上行为一致；3 在 xarch 模拟器上行为一致。

### 10.3 长度/地址自检

- 随机生成指令序列，校验：首地址偶数、长度 ∈ {4,6}、分支目标指向指令首字节。
- 校验 `e_flags` 与 profile 一致，混合 profile 链接必须失败。

### 10.4 模拟器要求

- `qemu-xarch`（linux-user）MUST：在 P0-ZERO 下消费 `0x0000` 前缀并继续；在 P0-NOP 下可直接复用 stock `qemu-riscv64`。
- 因子模式 MUST 能按 §3.4 触发/忽略 `xarch_factor_fault`。

---

## 附录：相关规范文档

- `spec/compat-matrix.md`：C 语言/库/工具参数的兼容矩阵
- `spec/xarch-instructions.md` / `spec/xarch-instructions.csv`：xarch 指令全表（对标 RISC-V，由 `scripts/gen-isa-table.py` 生成；`make isa-table`）
- `spec/factor-policy.md`：安全因子策略与 CSR 分配
