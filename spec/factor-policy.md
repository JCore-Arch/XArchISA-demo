# xarch 安全因子策略

- 版本：v0.7
- 状态：基线规范
- 关联文档：`spec/xarch-isa.md`（编码/ELF/ABI）、`spec/compat-matrix.md`（语言/工具/库）

> 本文件回答一个问题：**16 位因子到底控制什么、硬件如何校验、工具链如何生成。**
> 当前基线工具链对因子前缀按位透传；本文件定义对应的硬件检查模型与基线策略。

---

## 0. 术语

- **因子（factor）**：指令前的 16 位前缀 `F`，字段 `KIND[15:13] | ID[12:8] | PAYLOAD[7:0]`。
- **无因子**：`F = 0x0000`（逻辑值）；`0x0001` 为保留/兼容编码，不是真实因子。
- **检查点**：硬件在指令提交前执行因子校验的位置。
- **观察/警告/强制**：`off` / `warn` / `enforce` 三种模式。

---

## 1. 威胁模型与设计目标

### 1.1 资产

| 资产 | 说明 |
|---|---|
| 控制流完整性（CFI） | 间接调用/跳转/返回只能到达合法目标 |
| 内存访问约束 | 指针不能越界访问其他“颜色/域”的对象 |
| 权限隔离 | 低权限域不能执行高权限操作 |
| 密钥域隔离 | 不同 epoch/槽位的密钥不能混用 |
| 指针完整性 | 指针认证索引不能被伪造（预留） |

### 1.2 攻击者能力

- 可利用内存破坏漏洞（缓冲区溢出、UAF）改写数据/返回地址。
- 可构造 ROP/JOP 链。
- **不假设**能读取或暴力枚举全部因子（但 8 位载荷本身只有 256 种取值）。
- 不解决纯数据攻击、侧信道、物理攻击。

### 1.3 非目标

- 不是 CHERI 式完整 capability（因子不携带边界/权限位）。
- 不是每指令密码学 MAC（16 位装不下 MAC；它是标签/索引）。
- 不提供数据机密性（加密由 KEY 类因子选槽，算法另定）。

---

## 2. 因子空间

### 2.1 可用值

| 范围 | 数量 | 状态 |
|---|---|---|
| `0x0000` | 1 | 无因子 |
| `0x0001` | 1 | 保留（P0-NOP 的无因子线缆编码） |
| `KIND=0, 其余（0x0002–0x1FFF）` | 8190 | 不透明/实现定义（合法） |
| `KIND=1..7` | 7 × 32 × 256 = 57344 | 结构化因子 |

> 盲猜一个合法因子的概率上限：若只看 PAYLOAD 为 `1/256`；若同时猜 ID 为 `1/8192`。
> 因此因子是“概率性”防护，必须与域隔离/密钥配合，不能单独承担强完整性。

### 2.2 解码（C17）

位域布局由实现定义，**不要用 C bitfield**，用移位：

```c
#include <stdint.h>

#define XF_KIND(f)    (((uint16_t)(f) >> 13) & 0x7u)
#define XF_ID(f)      (((uint16_t)(f) >>  8) & 0x1Fu)
#define XF_PAYLOAD(f) ( (uint16_t)(f)        & 0xFFu)

static inline int xarch_factor_valid(uint16_t f) {
    return f != 0x0001u;                 /* 除保留值外均为合法因子 */
}
```

---

## 3. 因子类别

### 3.1 总表

| KIND | 名称 | ID 含义 | PAYLOAD 含义 | 生效指令类 |
|---|---|---|---|---|
| 0 | NONE / OPAQUE | — / 平台定义 | — / 平台定义 | 所有；`F=0` 无检查，其余不透明 |
| 1 | MEMTAG | 标签表/区域号（0–31） | 期望内存标签（0–255） | load / store |
| 2 | CFI | 标签类/函数组（0–31） | 期望控制流标签（0–255） | 间接 jump / call / ret |
| 3 | KEY | 密钥槽（0–31） | 密钥 epoch（0–255） | 加密/安全指令；可选普通指令 |
| 4 | PRIV | 策略表（0–31） | 权限域 id（0–255） | 所有敏感指令 |
| 5 | AUTH | 认证密钥索引（0–31） | 指针认证索引（0–255） | 地址形成/认证指令（预留） |
| 6–7 | 保留 | — | — | 触发非法因子异常 |

### 3.2 MEMTAG（内存标签）

- **模型**：类似 ARM MTE 的“颜色”。每个 16 字节内存粒度有一个 8 位标签，存放在**带外影子表**（RISC-V 指令里没有空闲位可做 in-band tag）。
- **检查**：`EA >> 4` 查 `ID` 选中的影子表，取标签 `T`；要求 `T == PAYLOAD`，否则 `MEMTAG mismatch`。
- **区域配置**：`ID` 选择 32 个区域之一；每个区域由 CSR 配置 `base/size/tag_base`。
- **未映射地址**：若 EA 不在任何已配置区域，按策略视为“无标签”并拒绝（enforce）或放行（observe）。
- **典型用途**：堆/栈/全局区分颜色；UAF 后重用对象改颜色，旧指针访问即触发。

### 3.3 CFI（控制流标签）

- **模型**：标签随指令走。分支指令的 `PAYLOAD` 是“期望标签”，目标指令自己的前缀 `PAYLOAD` 是“实际标签”；两者相等才允许跳转。
- **适用范围**：`jalr`（间接调用/跳转）、`ret`。直接 `jal`/条件分支可选检查（静态可验证，通常不需要）。
- **返回地址**：推荐叠加影子栈（硬件或软件），`ret` 同时校验影子栈与标签。
- **ID**：标签类/函数组，用于缩小碰撞域。
- **注意**：目标必须是某条指令的**前缀首字节**（ISA 规范 §4.3）；标签匹配也意味着目标对齐。

### 3.4 KEY（密钥 epoch）

- **模型**：硬件维护当前 `xfepoch`。`payload != xfepoch` 时，加密/安全指令拒绝执行。
- **ID**：选择密钥槽（32 个），密钥本身不放在 CSR 明文里，放在受保护的密钥存储。
- **用途**：密钥轮换、域隔离、防止跨 epoch 重放。
- **普通指令**：默认忽略 KEY 因子（或按策略拒绝），避免每条指令都做密钥检查。

### 3.5 PRIV（权限域）

- **模型**：硬件维护当前 `xfdomain`。`payload != xfdomain` 的敏感指令触发 `PRIV mismatch`。
- **ID**：选择策略表，定义“哪些指令类在该域可用”。
- **用途**：沙箱、插件隔离、内核/用户之外的第三层域。

### 3.6 AUTH（指针认证，预留）

- **模型**：`ID` 选密钥，`PAYLOAD` 选认证索引；配合未来的指针认证指令校验地址完整性。
- **v1 状态**：**不强制**。硬件可将其视为 no-op；编译器不主动生成，除非显式 `fac()`。
- **原因**：RISC-V 基础 ISA 没有 PAC 指令，需另行定义扩展。

---

## 4. 指令类 × 因子 允许矩阵

`✓` 允许；`opt` 可选/策略决定；`✗` 不允许（enforce 下触发 `kind not permitted`）。

| 指令类 | NONE | MEMTAG | CFI | KEY | PRIV | AUTH |
|---|---|---|---|---|---|---|
| load / store | ✓ | ✓ | ✗ | opt | ✓ | opt |
| 间接 jump / call / ret | ✓ | ✗ | ✓ | ✗ | ✓ | opt |
| 直接 branch / jal | ✓ | ✗ | opt | ✗ | ✓ | ✗ |
| 加密 / 安全指令 | ✓ | ✗ | ✗ | ✓ | ✓ | ✗ |
| 普通 ALU / 其它 | ✓ | ✗ | ✗ | ✗ | opt | ✗ |

- `-mfactor-strict`（汇编器）在 `✗` 组合上报错；默认仅警告。
- 硬件在 `enforce` 下对 `✗` 组合触发 `kind not permitted`。

---

## 5. 硬件策略与 CSR

### 5.1 CSR 分配（自定义区间 `0x800–0x8FF`）

| CSR | 地址 | 读写 | 作用 |
|---|---|---|---|
| `xfctrl` | 0x800 | RW | 全局：`[1:0]` mode（0=off,1=warn,2=enforce）；`[7:3]` 每类使能（bit3=KIND1…bit7=KIND5） |
| `xfstatus` | 0x801 | RO | 当前生效的 mode/使能快照 |
| `xfepoch` | 0x802 | RW | 当前 KEY epoch（8 位） |
| `xfdomain` | 0x803 | RW | 当前 PRIV 域（8 位） |
| `xfcfilabel` | 0x804 | RW | 当前 CFI 标签（8 位 + 类 5 位） |
| `xfmemidx` | 0x805 | RW | 选择要配置的 MEMTAG 区域（0–31） |
| `xfmembase` | 0x806 | RW | 区域基址 |
| `xfmemsize` | 0x807 | RW | 区域大小 |
| `xfmemtagbase` | 0x808 | RW | 影子标签表基址 |
| `xfauthidx` | 0x809 | RW | 选择 AUTH 密钥槽 |
| `xfauthkey` | 0x80A | RW | 写入密钥（受保护实现可只写） |
| `xffaultpc` | 0x80B | RO | 最近因子异常的指令地址（前缀首字节） |
| `xffaultfactor` | 0x80C | RO | 触发异常的因子 |
| `xffaultexpected` | 0x80D | RO | 期望值（标签/epoch/域） |
| `xffaultcause` | 0x80E | RO | 异常原因码（§5.3） |
| `xfver` | 0x80F | RO | 策略版本（`[15:8]` major，`[7:0]` minor） |

> CSR 具体编号在实现时以平台分配为准；这里固定一组便于工具链/模拟器对齐。

### 5.2 检查流程（单条指令）

```
decode F, I
  if F == 0:            # 无因子
      commit I; done
  if F == 0x0001:       # 保留（P0-NOP 无因子已在解码层归一化为 0）
      trap malformed
  if mode == off:       commit I; done
  if KIND(F) == 0:      # 不透明因子：平台实现定义；基线视为 no-op
      commit I; done
  if !enabled(KIND):    trap kind_disabled
  if !allowed(KIND, class(I)): trap kind_not_permitted
  compute expected(KIND, I)
  if PAYLOAD != expected: trap <kind>_mismatch
  commit I
```

- **精确异常**：检查 MUST 在指令提交前完成；load/store 不得产生部分副作用；控制流不得更新 PC。
- **trap 时 PC**：指向该指令的**前缀首字节**（与 ISA 规范一致）。
- **warn 模式**：记录 `xffault*` 但继续提交，便于灰度。

### 5.3 异常原因码

| 码 | 名称 | 说明 |
|---|---|---|
| 0 | none | — |
| 1 | kind_disabled | 该类因子未使能 |
| 2 | kind_not_permitted | 因子类与指令类不匹配 |
| 3 | memtag_mismatch | 内存标签不符 |
| 4 | cfi_mismatch | 控制流标签不符 |
| 5 | key_epoch_mismatch | 密钥 epoch 不符 |
| 6 | priv_domain_mismatch | 权限域不符 |
| 7 | auth_mismatch | 指针认证失败 |
| 8 | malformed_factor | 非法/保留因子 |

异常类型使用平台分配的 custom `mcause` 区间，并置 `mtval = 指令地址`（或按平台约定）。

### 5.4 异常/中断交互

- 因子检查在中断采样之前完成；若检查失败，按精确异常处理。
- 上下文切换 MUST 保存/恢复 `xfepoch`、`xfdomain`、`xfcfilabel`、`xfctrl`（以及区域配置，若按线程隔离）。
- 信号 `ucontext` SHOULD 包含因子上下文，保证 `sigreturn` 后一致。

---

## 6. 运行时与 ABI

- 因子是**指令局部**属性，不进入函数签名/调用约定（ISA 规范 §8.3）。
- 运行时（或内核）在进入 factor-aware 代码前配置 `xfctrl` 与各域 CSR。
- 动态链接器：
  - PLT/GOT stub 默认使用无因子（`F=0`），除非显式配置；
  - 不允许跨因子边界做链接器松弛（若实现 relaxation，只能在同一因子内）。
- `setjmp/longjmp`、`siglongjmp` SHOULD 保存/恢复因子上下文（至少 `xfcfilabel`）。
- 线程：因子上下文按线程隔离；TLS 中保存用户态可见部分。

---

## 7. 编译器策略

### 7.1 生成粒度

| 选项 | 行为 | 代码膨胀 | 建议 |
|---|---|---|---|
| `-mfactor=all` | 每条指令都带默认因子 | 32 位指令 +50%，RVC +100% | 强安全场景 |
| `-mfactor=safe-only` | 只给 load/store、间接控制流、加密指令加因子 | 约 +10%–25% | **默认推荐** |
| `-mfactor=none` | 全部无因子 | 0（但仍有前缀字节） | 兼容/基线 |
| `-mno-prefix` | 不写前缀（P1-RV） | 0 | 纯 RISC-V 对照 |

> 当前 v0.7 工具链已实现的参数为 `-mfactor=0xN|none`；按指令类别筛选的 `-mfactor=safe-only` 与函数级 `__attribute__((xarch_factor(...)))` 属于后续硬件策略阶段规划项。

### 7.2 默认因子来源

优先级从高到低：

1. 源码显式 `fac(0xN)`；
2. 函数属性 `__attribute__((xarch_factor(0xN)))`；
3. 命令行 `-mfactor=0xN`；
4. 内置默认（**`0x0012`**，见 ISA §5.1）。

本项目约定：手写汇编、CRT/运行时以及 `xarch-cc1` 生成的代码，对每条指令显式写
`fac(0x0012)`；`-mfactor=none` 时写 `fac(0)`。

### 7.3 优化约束

- 因子变更点 MUST 视为**屏障**：编译器不得把带因子的访存/控制流与无因子指令随意重排、合并或删除。
- 不允许把两条不同因子的指令合并成一条。
- 内联：被内联函数的因子属性随指令保留；冲突时以指令级 `fac()` 为准。
- 内联汇编：用户显式 `fac()` 优先，编译器不得改写。

### 7.4 属性与内置

```c
__attribute__((xarch_factor(0x2008)))   /* KIND=1 MEMTAG, ID=0, PAYLOAD=8 */
void secure_copy(void *dst, const void *src, unsigned long n);
```

- 属性只影响该函数体内生成的指令，不改变 ABI。
- 提供 `__builtin_xarch_factor()`（可选）用于在表达式上下文中标注。

---

## 8. 汇编器 / 链接器

| 组件 | 规则 |
|---|---|
| `as` | 校验 `fac()`：非法/保留值报错；`fac()` 仅限可执行节且必须紧跟指令 |
| `as` | `.factor` 设置默认；`.factor none` 清除；`.factor default` 恢复 `--factor-default` |
| `as` | 数据段不发射前缀；伪指令展开后逐条加前缀 |
| `ld` | 保留输入段的因子；不跨因子边界松弛 |
| `ld` | PLT/GOT stub 默认 `F=0`，可用脚本/选项覆盖 |
| `ld` | `R_XARCH_*` 重定位的 `r_offset` 指向前缀首字节 |
| `objdump` | 显式因子显示 `fac(0xNNNN)`，无因子显示 `fac(none)`；提供 `-M xarch-factor` 显示 KIND/ID/PAYLOAD 名称 |

---

## 9. 模拟器（qemu-xarch）

- 实现 §5 的 CSR 与检查流程；支持 `off/warn/enforce`。
- 提供故障注入：`-xarch-factor-inject=pc,factor` 用于测试异常路径。
- P0-NOP 下可直接复用 stock `qemu-riscv64`（因子必须全为 0）。
- P0-ZERO / 因子模式需要 `qemu-xarch`。

---

## 10. 安全分析与局限

| 问题 | 说明 | 缓解 |
|---|---|---|
| 8 位载荷可猜 | 盲猜成功率 `1/256` | 叠加 ID（`1/8192`）、域隔离、随机化 |
| 非密码学 | 因子不是 MAC，可被篡改 | 需要完整性时配合 KEY/签名 |
| 无前缀代码绕过 | `F=0` 不检查 | enforce 时隔离/拒绝无因子二进制 |
| 数据攻击 | 不保护纯数据流 | 需内存标签/加密 |
| 侧信道 | 不解决缓存/时序 | 另做 |
| 性能 | 每指令解码多 16 位；检查有开销 | `safe-only` + 硬件并行检查 |
| 返回地址 | 单靠标签可能被复用 | 叠加影子栈 |

---

## 11. 部署路径

| 阶段 | 模式 | 工具链 | 目标 |
|---|---|---|---|
| P1 观察 | `off` | `-mfactor=safe-only` | 只生成因子，不检查；评估体积/性能 |
| P2 警告 | `warn` | 同上 | 收集不匹配，修复兼容问题 |
| P3 强制 | `enforce` | 同上 + 严格策略 | 生产启用 |
| P4 扩展 | `enforce` | 增加 AUTH/KEY | 指针认证、密钥轮换 |

- 每个二进制在 `.note.xarch` 中记录 `factor=observe|warn|enforce` 与策略版本，便于加载器决策。
- 加载器 SHOULD 拒绝“声明 enforce 但实际含 `F=0` 敏感指令”的二进制。

---

## 12. 基线默认配置（建议）

| 参数 | 默认 |
|---|---|
| `-mfactor` | `safe-only` |
| MEMTAG | 对 load/store 生成，`ID=0`，`PAYLOAD` 由分配器/栈帧决定 |
| CFI | 对间接 call/jump/ret 生成，`ID=0` |
| KEY / PRIV / AUTH | 不主动生成 |
| 硬件 mode | 产品默认 `enforce`；开发默认 `warn` |
| 未知/未映射区域 | enforce 下拒绝 |

---

## 13. 开放问题

| 编号 | 问题 | 当前倾向 |
|---|---|---|
| F1 | 影子标签表布局（16B/条？压缩？） | 16B 粒度，1 字节/条，按区域配置 |
| F2 | 返回地址用标签还是影子栈 | 标签 + 影子栈双保险 |
| F3 | CSR 编号最终分配 | 先用 0x800–0x80F |
| F4 | 异常码与 `mcause` 区间 | 平台分配 |
| F5 | 是否把因子写入 DWARF | 可选 `.debug_xarch_factor` |
| F6 | 链接器松弛是否跨因子 | 禁止 |
| F7 | 因子与 ASLR/PIE 的交互 | 区域基址运行时随机化 |
| F8 | 性能预算 | safe-only 目标 < 15% |
