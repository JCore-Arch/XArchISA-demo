# xarch-fsim RVC 全系统测试：全部使用汇编器 c.* 助记符
# 期望 UART 输出 "AB\n0\n"
    .text
    .globl _start
_start:
    li a0, 0x10000000          # UART 基址

    # 'A' = 65：c.li 16 + 3x c.addi 16 + c.addi 1
    c.li a1, 16
    c.addi a1, 16              # 32
    c.addi a1, 16              # 48
    c.addi a1, 16              # 64
    c.addi a1, 1               # 65 'A'
    c.sw a1, 0(a0)
    c.addi a1, 1               # 66 'B'
    c.sw a1, 0(a0)
    c.li a1, 10                # '\n'
    c.sw a1, 0(a0)

    # 栈与压缩访存：c.addi4spn / c.sw / c.lw / c.swsp / c.lwsp
    li sp, 0x00800000          # 裸机入口未设置 sp
    addi sp, sp, -16
    c.addi4spn s0, sp, 16      # s0 = 原 sp（RAM 中部）
    c.li a2, 7
    c.sw a2, 0(s0)
    c.lw a3, 0(s0)
    c.swsp a3, 0(sp)
    c.lwsp a2, 0(sp)           # a2 = 7
.Lloop:
    c.addi a3, -1
    c.bnez a3, .Lloop          # a3 减到 0

    # 用 RVC 算术构造 '0'=48：7 +1 ->8, <<3 ->64, >>1 ->32, +16 ->48
    c.li a3, 1
    c.add a2, a3
    c.slli a2, 3
    c.srli a2, 1
    c.addi a2, 16
    c.mv a1, a2
    c.sw a1, 0(a0)

    c.addi a2, -16             # 32
    c.addi a2, -22             # 10 '\n'
    c.mv a1, a2
    c.sw a1, 0(a0)

    addi sp, sp, 16
    li t0, 0x10002000          # shutdown 端口
    sw zero, 0(t0)
