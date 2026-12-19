# xarch 指令全表（对标 RISC-V）

- 版本：v1.0
- 生成脚本：`scripts/gen-isa-table.py`
- 数据源：RISC-V 非特权/特权 ISA 手册 + xarch 前缀规则

## 编码约定

- 每条 xarch 指令 = `[16-bit 因子前缀 F][标准 RISC-V 指令 I]`。
- 32 位 I：总长 **6 字节**；16 位 RVC I：总长 **4 字节**。
- 无因子逻辑值 `F=0x0000`；P0-NOP 线缆编码为 `0x0001`，P0-ZERO 为 `0x0000`。
- 明确因子 `F=0x0002..0xFFFF` 原样写入（`0x0001` 保留）。
- PC 按字节计；所有指令首地址为偶数；分支目标必须指向某指令前缀首字节。

## 支持图例

- `as`：`xarch-as` 当前可汇编；`sim`：`xarch-sim` 可执行；
- `cc`：`xarch-cc1` 可生成；`objdump`：`xarch-objdump` 可反汇编。
- `—` 表示规范已定义但当前工具尚未实现。

## 指令表

### RV64I（基础整数）

| 助记符 | 格式 | opcode | funct3 | funct7 | funct6 | funct5 | 立即数/说明 | xarch 长度 | as | sim | cc | objdump |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| `lui` | U | 0x37 |  |  |  |  | imm[31:12] | 6 | Y | Y | Y | Y |
| `auipc` | U | 0x17 |  |  |  |  | imm[31:12] | 6 | Y | Y | Y | Y |
| `jal` | J | 0x6F |  |  |  |  | imm[20\|10:1\|11\|19:12] | 6 | Y | Y | Y | Y |
| `jalr` | I | 0x67 | 0 |  |  |  | imm[11:0] | 6 | Y | Y | Y | Y |
| `lb` | I | 0x03 | 0 |  |  |  | imm[11:0] | 6 | Y | Y | Y | Y |
| `lh` | I | 0x03 | 1 |  |  |  | imm[11:0] | 6 | Y | Y | Y | Y |
| `lw` | I | 0x03 | 2 |  |  |  | imm[11:0] | 6 | Y | Y | Y | Y |
| `ld` | I | 0x03 | 3 |  |  |  | imm[11:0] | 6 | Y | Y | Y | Y |
| `lbu` | I | 0x03 | 4 |  |  |  | imm[11:0] | 6 | Y | Y | Y | Y |
| `lhu` | I | 0x03 | 5 |  |  |  | imm[11:0] | 6 | Y | Y | Y | Y |
| `lwu` | I | 0x03 | 6 |  |  |  | imm[11:0] | 6 | Y | Y | Y | Y |
| `addi` | I | 0x13 | 0 |  |  |  | imm[11:0] | 6 | Y | Y | Y | Y |
| `slti` | I | 0x13 | 2 |  |  |  | imm[11:0] | 6 | Y | Y | Y | Y |
| `sltiu` | I | 0x13 | 3 |  |  |  | imm[11:0] | 6 | Y | Y | Y | Y |
| `xori` | I | 0x13 | 4 |  |  |  | imm[11:0] | 6 | Y | Y | Y | Y |
| `ori` | I | 0x13 | 6 |  |  |  | imm[11:0] | 6 | Y | Y | Y | Y |
| `andi` | I | 0x13 | 7 |  |  |  | imm[11:0] | 6 | Y | Y | Y | Y |
| `slli` | I | 0x13 | 1 |  | 0x00 |  | shamt[5:0] | 6 | Y | Y | Y | Y |
| `srli` | I | 0x13 | 5 |  | 0x00 |  | shamt[5:0] | 6 | Y | Y | Y | Y |
| `srai` | I | 0x13 | 5 |  | 0x10 |  | shamt[5:0] | 6 | Y | Y | Y | Y |
| `sb` | S | 0x23 | 0 |  |  |  | imm[11:5\|4:0] | 6 | Y | Y | Y | Y |
| `sh` | S | 0x23 | 1 |  |  |  | imm[11:5\|4:0] | 6 | Y | Y | Y | Y |
| `sw` | S | 0x23 | 2 |  |  |  | imm[11:5\|4:0] | 6 | Y | Y | Y | Y |
| `sd` | S | 0x23 | 3 |  |  |  | imm[11:5\|4:0] | 6 | Y | Y | Y | Y |
| `beq` | B | 0x63 | 0 |  |  |  | imm[12\|10:5\|4:1\|11] | 6 | Y | Y | Y | Y |
| `bne` | B | 0x63 | 1 |  |  |  | imm[12\|10:5\|4:1\|11] | 6 | Y | Y | Y | Y |
| `blt` | B | 0x63 | 4 |  |  |  | imm[12\|10:5\|4:1\|11] | 6 | Y | Y | Y | Y |
| `bge` | B | 0x63 | 5 |  |  |  | imm[12\|10:5\|4:1\|11] | 6 | Y | Y | Y | Y |
| `bltu` | B | 0x63 | 6 |  |  |  | imm[12\|10:5\|4:1\|11] | 6 | Y | Y | Y | Y |
| `bgeu` | B | 0x63 | 7 |  |  |  | imm[12\|10:5\|4:1\|11] | 6 | Y | Y | Y | Y |
| `add` | R | 0x33 | 0 | 0x00 |  |  |  | 6 | Y | Y | Y | Y |
| `sub` | R | 0x33 | 0 | 0x20 |  |  |  | 6 | Y | Y | Y | Y |
| `sll` | R | 0x33 | 1 | 0x00 |  |  |  | 6 | Y | Y | Y | Y |
| `slt` | R | 0x33 | 2 | 0x00 |  |  |  | 6 | Y | Y | Y | Y |
| `sltu` | R | 0x33 | 3 | 0x00 |  |  |  | 6 | Y | Y | Y | Y |
| `xor` | R | 0x33 | 4 | 0x00 |  |  |  | 6 | Y | Y | Y | Y |
| `srl` | R | 0x33 | 5 | 0x00 |  |  |  | 6 | Y | Y | Y | Y |
| `sra` | R | 0x33 | 5 | 0x20 |  |  |  | 6 | Y | Y | Y | Y |
| `or` | R | 0x33 | 6 | 0x00 |  |  |  | 6 | Y | Y | Y | Y |
| `and` | R | 0x33 | 7 | 0x00 |  |  |  | 6 | Y | Y | Y | Y |
| `addiw` | I | 0x1B | 0 |  |  |  | imm[11:0] | 6 | Y | Y | Y | Y |
| `slliw` | I | 0x1B | 1 | 0x00 |  |  | shamt[4:0] | 6 | Y | Y | Y | Y |
| `srliw` | I | 0x1B | 5 | 0x00 |  |  | shamt[4:0] | 6 | Y | Y | Y | Y |
| `sraiw` | I | 0x1B | 5 | 0x20 |  |  | shamt[4:0] | 6 | Y | Y | Y | Y |
| `addw` | R | 0x3B | 0 | 0x00 |  |  |  | 6 | Y | Y | Y | Y |
| `subw` | R | 0x3B | 0 | 0x20 |  |  |  | 6 | Y | Y | Y | Y |
| `sllw` | R | 0x3B | 1 | 0x00 |  |  |  | 6 | Y | Y | Y | Y |
| `srlw` | R | 0x3B | 5 | 0x00 |  |  |  | 6 | Y | Y | Y | Y |
| `sraw` | R | 0x3B | 5 | 0x20 |  |  |  | 6 | Y | Y | Y | Y |
| `fence` | I | 0x0F | 0 |  |  |  | fm\|pred\|succ | 6 | Y | Y | — | Y |

### M（乘除）

| 助记符 | 格式 | opcode | funct3 | funct7 | funct6 | funct5 | 立即数/说明 | xarch 长度 | as | sim | cc | objdump |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| `mul` | R | 0x33 | 0 | 0x01 |  |  |  | 6 | Y | Y | Y | Y |
| `mulh` | R | 0x33 | 1 | 0x01 |  |  |  | 6 | Y | Y | Y | Y |
| `mulhsu` | R | 0x33 | 2 | 0x01 |  |  |  | 6 | Y | Y | Y | Y |
| `mulhu` | R | 0x33 | 3 | 0x01 |  |  |  | 6 | Y | Y | Y | Y |
| `div` | R | 0x33 | 4 | 0x01 |  |  |  | 6 | Y | Y | Y | Y |
| `divu` | R | 0x33 | 5 | 0x01 |  |  |  | 6 | Y | Y | Y | Y |
| `rem` | R | 0x33 | 6 | 0x01 |  |  |  | 6 | Y | Y | Y | Y |
| `remu` | R | 0x33 | 7 | 0x01 |  |  |  | 6 | Y | Y | Y | Y |
| `mulw` | R | 0x3B | 0 | 0x01 |  |  |  | 6 | Y | Y | Y | Y |
| `divw` | R | 0x3B | 4 | 0x01 |  |  |  | 6 | Y | Y | Y | Y |
| `divuw` | R | 0x3B | 5 | 0x01 |  |  |  | 6 | Y | Y | Y | Y |
| `remw` | R | 0x3B | 6 | 0x01 |  |  |  | 6 | Y | Y | Y | Y |
| `remuw` | R | 0x3B | 7 | 0x01 |  |  |  | 6 | Y | Y | Y | Y |

### A（原子）

| 助记符 | 格式 | opcode | funct3 | funct7 | funct6 | funct5 | 立即数/说明 | xarch 长度 | as | sim | cc | objdump |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| `lr.w` | R | 0x2F | 2 |  |  | 0x02 | aq/rl 位；rs2=0 | 6 | Y | Y | — | Y |
| `lr.d` | R | 0x2F | 3 |  |  | 0x02 | aq/rl 位；rs2=0 | 6 | Y | Y | — | Y |
| `sc.w` | R | 0x2F | 2 |  |  | 0x03 | aq/rl 位； | 6 | Y | Y | — | Y |
| `sc.d` | R | 0x2F | 3 |  |  | 0x03 | aq/rl 位； | 6 | Y | Y | — | Y |
| `amoswap.w` | R | 0x2F | 2 |  |  | 0x01 | aq/rl 位； | 6 | Y | Y | — | Y |
| `amoswap.d` | R | 0x2F | 3 |  |  | 0x01 | aq/rl 位； | 6 | Y | Y | — | Y |
| `amoadd.w` | R | 0x2F | 2 |  |  | 0x00 | aq/rl 位； | 6 | Y | Y | — | Y |
| `amoadd.d` | R | 0x2F | 3 |  |  | 0x00 | aq/rl 位； | 6 | Y | Y | — | Y |
| `amoxor.w` | R | 0x2F | 2 |  |  | 0x04 | aq/rl 位； | 6 | Y | Y | — | Y |
| `amoxor.d` | R | 0x2F | 3 |  |  | 0x04 | aq/rl 位； | 6 | Y | Y | — | Y |
| `amoand.w` | R | 0x2F | 2 |  |  | 0x0C | aq/rl 位； | 6 | Y | Y | — | Y |
| `amoand.d` | R | 0x2F | 3 |  |  | 0x0C | aq/rl 位； | 6 | Y | Y | — | Y |
| `amoor.w` | R | 0x2F | 2 |  |  | 0x08 | aq/rl 位； | 6 | Y | Y | — | Y |
| `amoor.d` | R | 0x2F | 3 |  |  | 0x08 | aq/rl 位； | 6 | Y | Y | — | Y |
| `amomin.w` | R | 0x2F | 2 |  |  | 0x10 | aq/rl 位； | 6 | Y | Y | — | Y |
| `amomin.d` | R | 0x2F | 3 |  |  | 0x10 | aq/rl 位； | 6 | Y | Y | — | Y |
| `amomax.w` | R | 0x2F | 2 |  |  | 0x14 | aq/rl 位； | 6 | Y | Y | — | Y |
| `amomax.d` | R | 0x2F | 3 |  |  | 0x14 | aq/rl 位； | 6 | Y | Y | — | Y |
| `amominu.w` | R | 0x2F | 2 |  |  | 0x18 | aq/rl 位； | 6 | Y | Y | — | Y |
| `amominu.d` | R | 0x2F | 3 |  |  | 0x18 | aq/rl 位； | 6 | Y | Y | — | Y |
| `amomaxu.w` | R | 0x2F | 2 |  |  | 0x1C | aq/rl 位； | 6 | Y | Y | — | Y |
| `amomaxu.d` | R | 0x2F | 3 |  |  | 0x1C | aq/rl 位； | 6 | Y | Y | — | Y |

### F（单精度浮点）

| 助记符 | 格式 | opcode | funct3 | funct7 | funct6 | funct5 | 立即数/说明 | xarch 长度 | as | sim | cc | objdump |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| `flw` | I | 0x07 | 2 |  |  |  | imm[11:0] | 6 | — | — | — | — |
| `fsw` | S | 0x27 | 2 |  |  |  | imm[11:0] | 6 | — | — | — | — |
| `fmadd.s` | R4 | 0x43 | rm |  |  |  | fmt=00 | 6 | — | — | — | — |
| `fmsub.s` | R4 | 0x47 | rm |  |  |  | fmt=00 | 6 | — | — | — | — |
| `fnmsub.s` | R4 | 0x4B | rm |  |  |  | fmt=00 | 6 | — | — | — | — |
| `fnmadd.s` | R4 | 0x4F | rm |  |  |  | fmt=00 | 6 | — | — | — | — |
| `fadd.s` | R | 0x53 | rm | 0x00 |  |  |  | 6 | — | — | — | — |
| `fsub.s` | R | 0x53 | rm | 0x04 |  |  |  | 6 | — | — | — | — |
| `fmul.s` | R | 0x53 | rm | 0x08 |  |  |  | 6 | — | — | — | — |
| `fdiv.s` | R | 0x53 | rm | 0x0C |  |  |  | 6 | — | — | — | — |
| `fsqrt.s` | R | 0x53 | rm | 0x2C |  |  | rs2=0（fsqrt） | 6 | — | — | — | — |
| `fsgnj.s` | R | 0x53 | 0 | 0x10 |  |  |  | 6 | — | — | — | — |
| `fsgnjn.s` | R | 0x53 | 1 | 0x10 |  |  |  | 6 | — | — | — | — |
| `fsgnjx.s` | R | 0x53 | 2 | 0x10 |  |  |  | 6 | — | — | — | — |
| `fmin.s` | R | 0x53 | 0 | 0x14 |  |  |  | 6 | — | — | — | — |
| `fmax.s` | R | 0x53 | 1 | 0x14 |  |  |  | 6 | — | — | — | — |
| `fcvt.w.s` | R | 0x53 | rm | 0x60 |  |  | rs2=0 | 6 | — | — | — | — |
| `fcvt.wu.s` | R | 0x53 | rm | 0x60 |  |  | rs2=1 | 6 | — | — | — | — |
| `fmv.x.w` | R | 0x53 | 0 | 0x70 |  |  | rs2=0 | 6 | — | — | — | — |
| `feq.s` | R | 0x53 | 2 | 0x50 |  |  |  | 6 | — | — | — | — |
| `flt.s` | R | 0x53 | 1 | 0x50 |  |  |  | 6 | — | — | — | — |
| `fle.s` | R | 0x53 | 0 | 0x50 |  |  |  | 6 | — | — | — | — |
| `fclass.s` | R | 0x53 | 1 | 0x70 |  |  | rs2=0 | 6 | — | — | — | — |
| `fcvt.s.w` | R | 0x53 | rm | 0x68 |  |  | rs2=0 | 6 | — | — | — | — |
| `fcvt.s.wu` | R | 0x53 | rm | 0x68 |  |  | rs2=1 | 6 | — | — | — | — |
| `fmv.w.x` | R | 0x53 | 0 | 0x78 |  |  | rs2=0 | 6 | — | — | — | — |

### D（双精度浮点）

| 助记符 | 格式 | opcode | funct3 | funct7 | funct6 | funct5 | 立即数/说明 | xarch 长度 | as | sim | cc | objdump |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| `fld` | I | 0x07 | 3 |  |  |  | imm[11:0] | 6 | — | — | — | — |
| `fsd` | S | 0x27 | 3 |  |  |  | imm[11:0] | 6 | — | — | — | — |
| `fmadd.d` | R4 | 0x43 | rm |  |  |  | fmt=01 | 6 | — | — | — | — |
| `fmsub.d` | R4 | 0x47 | rm |  |  |  | fmt=01 | 6 | — | — | — | — |
| `fnmsub.d` | R4 | 0x4B | rm |  |  |  | fmt=01 | 6 | — | — | — | — |
| `fnmadd.d` | R4 | 0x4F | rm |  |  |  | fmt=01 | 6 | — | — | — | — |
| `fadd.d` | R | 0x53 | rm | 0x01 |  |  |  | 6 | — | — | — | — |
| `fsub.d` | R | 0x53 | rm | 0x05 |  |  |  | 6 | — | — | — | — |
| `fmul.d` | R | 0x53 | rm | 0x09 |  |  |  | 6 | — | — | — | — |
| `fdiv.d` | R | 0x53 | rm | 0x0D |  |  |  | 6 | — | — | — | — |
| `fsqrt.d` | R | 0x53 | rm | 0x2D |  |  | rs2=0（fsqrt） | 6 | — | — | — | — |
| `fsgnj.d` | R | 0x53 | 0 | 0x11 |  |  |  | 6 | — | — | — | — |
| `fsgnjn.d` | R | 0x53 | 1 | 0x11 |  |  |  | 6 | — | — | — | — |
| `fsgnjx.d` | R | 0x53 | 2 | 0x11 |  |  |  | 6 | — | — | — | — |
| `fmin.d` | R | 0x53 | 0 | 0x15 |  |  |  | 6 | — | — | — | — |
| `fmax.d` | R | 0x53 | 1 | 0x15 |  |  |  | 6 | — | — | — | — |
| `fcvt.s.d` | R | 0x53 | rm | 0x20 |  |  | rs2=1 | 6 | — | — | — | — |
| `fcvt.d.s` | R | 0x53 | rm | 0x21 |  |  | rs2=0 | 6 | — | — | — | — |
| `feq.d` | R | 0x53 | 2 | 0x51 |  |  |  | 6 | — | — | — | — |
| `flt.d` | R | 0x53 | 1 | 0x51 |  |  |  | 6 | — | — | — | — |
| `fle.d` | R | 0x53 | 0 | 0x51 |  |  |  | 6 | — | — | — | — |
| `fclass.d` | R | 0x53 | 1 | 0x71 |  |  | rs2=0 | 6 | — | — | — | — |
| `fcvt.w.d` | R | 0x53 | rm | 0x61 |  |  | rs2=0 | 6 | — | — | — | — |
| `fcvt.wu.d` | R | 0x53 | rm | 0x61 |  |  | rs2=1 | 6 | — | — | — | — |
| `fcvt.d.w` | R | 0x53 | rm | 0x69 |  |  | rs2=0 | 6 | — | — | — | — |
| `fcvt.d.wu` | R | 0x53 | rm | 0x69 |  |  | rs2=1 | 6 | — | — | — | — |
| `fmv.x.d` | R | 0x53 | 0 | 0x71 |  |  | rs2=0 | 6 | — | — | — | — |
| `fmv.d.x` | R | 0x53 | 0 | 0x79 |  |  | rs2=0 | 6 | — | — | — | — |

### C（压缩指令）

| 助记符 | 格式 | quadrant | funct3 | funct2 | 立即数/说明 | xarch 长度 | as | sim | cc | objdump |
|---|---|---|---|---|---|---|---|---|---|---|
| `c.addi4spn` | RVC | 0 | 0 |  | nzuimm | 4 | Y | Y | — | Y |
| `c.fld` | RVC | 0 | 1 |  | uimm（RV64） | 4 | — | — | — | — |
| `c.lw` | RVC | 0 | 2 |  | uimm | 4 | Y | Y | — | Y |
| `c.ld` | RVC | 0 | 3 |  | uimm（RV64） | 4 | Y | Y | — | Y |
| `c.fsd` | RVC | 0 | 5 |  | uimm | 4 | — | — | — | — |
| `c.sw` | RVC | 0 | 6 |  | uimm | 4 | Y | Y | — | Y |
| `c.sd` | RVC | 0 | 7 |  | uimm（RV64） | 4 | Y | Y | — | Y |
| `c.nop` | RVC | 1 | 0 |  | rd=0, imm=0 | 4 | Y | Y | — | Y |
| `c.addi` | RVC | 1 | 0 |  | imm | 4 | Y | Y | — | Y |
| `c.addiw` | RVC | 1 | 1 |  | RV64；RV32 为 c.jal | 4 | Y | Y | — | Y |
| `c.li` | RVC | 1 | 2 |  | imm | 4 | Y | Y | — | Y |
| `c.addi16sp` | RVC | 1 | 3 |  | rd=2 | 4 | Y | Y | — | Y |
| `c.lui` | RVC | 1 | 3 |  | rd!=0,2 | 4 | Y | Y | — | Y |
| `c.srli` | RVC | 1 | 4 | 00 | shamt | 4 | Y | Y | — | Y |
| `c.srai` | RVC | 1 | 4 | 01 | shamt | 4 | Y | Y | — | Y |
| `c.andi` | RVC | 1 | 4 | 10 | imm | 4 | Y | Y | — | Y |
| `c.sub` | RVC | 1 | 4 | 11 | funct2=00 | 4 | Y | Y | — | Y |
| `c.xor` | RVC | 1 | 4 | 11 | funct2=01 | 4 | Y | Y | — | Y |
| `c.or` | RVC | 1 | 4 | 11 | funct2=10 | 4 | Y | Y | — | Y |
| `c.and` | RVC | 1 | 4 | 11 | funct2=11 | 4 | Y | Y | — | Y |
| `c.subw` | RVC | 1 | 4 | 11 | funct2=00, bit12=1 | 4 | Y | Y | — | Y |
| `c.addw` | RVC | 1 | 4 | 11 | funct2=01, bit12=1 | 4 | Y | Y | — | Y |
| `c.j` | RVC | 1 | 5 |  | imm | 4 | Y | Y | — | Y |
| `c.beqz` | RVC | 1 | 6 |  | imm | 4 | Y | Y | — | Y |
| `c.bnez` | RVC | 1 | 7 |  | imm | 4 | Y | Y | — | Y |
| `c.slli` | RVC | 2 | 0 |  | shamt | 4 | Y | Y | — | Y |
| `c.fldsp` | RVC | 2 | 1 |  | uimm（RV64） | 4 | — | — | — | — |
| `c.lwsp` | RVC | 2 | 2 |  | uimm | 4 | Y | Y | — | Y |
| `c.ldsp` | RVC | 2 | 3 |  | uimm（RV64） | 4 | Y | Y | — | Y |
| `c.jr` | RVC | 2 | 4 |  | bit12=0, rs2=0, rd!=0 | 4 | Y | Y | — | Y |
| `c.mv` | RVC | 2 | 4 |  | bit12=0, rs2!=0 | 4 | Y | Y | — | Y |
| `c.ebreak` | RVC | 2 | 4 |  | bit12=1, rd=0, rs2=0 | 4 | Y | Y | — | Y |
| `c.jalr` | RVC | 2 | 4 |  | bit12=1, rs2=0, rd!=0 | 4 | Y | Y | — | Y |
| `c.add` | RVC | 2 | 4 |  | bit12=1, rs2!=0 | 4 | Y | Y | — | Y |
| `c.fsdsp` | RVC | 2 | 5 |  | uimm | 4 | — | — | — | — |
| `c.swsp` | RVC | 2 | 6 |  | uimm | 4 | Y | Y | — | Y |
| `c.sdsp` | RVC | 2 | 7 |  | uimm | 4 | Y | Y | — | Y |

### Zicsr（CSR）

| 助记符 | 格式 | opcode | funct3 | funct7 | funct6 | funct5 | 立即数/说明 | xarch 长度 | as | sim | cc | objdump |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| `csrrw` | I | 0x73 | 1 |  |  |  | csr[11:0] | 6 | Y | Y | — | Y |
| `csrrs` | I | 0x73 | 2 |  |  |  | csr[11:0] | 6 | Y | Y | — | Y |
| `csrrc` | I | 0x73 | 3 |  |  |  | csr[11:0] | 6 | Y | Y | — | Y |
| `csrrwi` | I | 0x73 | 5 |  |  |  | csr[11:0] | 6 | Y | Y | — | Y |
| `csrrsi` | I | 0x73 | 6 |  |  |  | csr[11:0] | 6 | Y | Y | — | Y |
| `csrrci` | I | 0x73 | 7 |  |  |  | csr[11:0] | 6 | Y | Y | — | Y |

### Zifencei（指令流同步）

| 助记符 | 格式 | opcode | funct3 | funct7 | funct6 | funct5 | 立即数/说明 | xarch 长度 | as | sim | cc | objdump |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| `fence.i` | I | 0x0F | 1 |  |  |  |  | 6 | Y | Y | — | Y |

### Priv（特权/系统）

| 助记符 | 格式 | opcode | funct3 | funct7 | funct6 | funct5 | 立即数/说明 | xarch 长度 | as | sim | cc | objdump |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| `ecall` | SYSTEM | 0x73 | 0 |  |  |  | 0x000 | 6 | Y | Y | — | Y |
| `ebreak` | SYSTEM | 0x73 | 0 |  |  |  | 0x001 | 6 | Y | Y | — | Y |
| `sret` | SYSTEM | 0x73 | 0 |  |  |  | 0x102 | 6 | — | — | — | — |
| `mret` | SYSTEM | 0x73 | 0 |  |  |  | 0x302 | 6 | Y | — | — | — |
| `wfi` | SYSTEM | 0x73 | 0 |  |  |  | 0x105 | 6 | Y | — | — | — |
| `sfence.vma` | SYSTEM | 0x73 | 0 | 0x09 |  |  | rs2\|0x120 | 6 | — | — | — | — |

## 伪指令（汇编器/编译器）

| 伪指令 | 展开 | 说明 |
|---|---|---|
| `nop` | `addi x0,x0,0` |  |
| `ret` | `jalr x0,0(ra)` |  |
| `mv rd,rs` | `addi rd,rs,0` |  |
| `li rd,imm` | `addi / lui+addi` | ≤32 位 |
| `la rd,sym` | `lui+addi` | 绝对地址；PC 相对版本待补 |
| `j label` | `jal x0,label` |  |
| `jr rs` | `jalr x0,0(rs)` |  |
| `call label` | `jal ra,label` | 短程 |
| `beqz/bnez` | `beq/bne rs,x0` |  |
| `neg` | `sub rd,x0,rs` |  |
| `not` | `xori rd,rs,-1` |  |
| `seqz` | `sltiu rd,rs,1` |  |
| `snez` | `sltu rd,x0,rs` |  |
| `sltz/sgtz` | `slt` |  |
| `ble/bgt/bleu/bgtu` | `交换 rs1/rs2 的 bge/blt` |  |

## 示例编码

| 汇编 | xarch 字节（P0-NOP） |
|---|---|
| `fac(0x0012) addi a0,a1,1` | `12 00 13 85 15 00` |
| `fac(0) addi a0,a1,1` | `01 00 13 85 15 00` |
| `fac(0x2008) ld a0,0(a1)` | `08 20 03 b5 05 00` |
| `fac(0) c.nop` | `01 00 01 00` |

## 统计

- 指令行数：**189**
- 32 位：152；RVC：37

> 由 `scripts/gen-isa-table.py` 生成，请勿手工编辑。
