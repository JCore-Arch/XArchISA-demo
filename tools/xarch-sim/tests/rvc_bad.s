    .text
    .globl _start
_start:
    .half 0x0000        # 非法 RVC：c.addi4spn 立即数为 0
