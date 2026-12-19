# SPDX-License-Identifier: BSD-3-Clause
.DEFAULT_GOAL := all
.PHONY: all test full-test fsim-test os-test robustness-test fuzz-elf diff-gcc check help \
        sanitize sanitize-test \
        os os-run os-preempt os-pmp os-console os-disasm \
        isa-table isa-table-check clean clean-logs distclean

CC_BIN      := tools/bin/xarch-gcc
FSIM_BIN    := tools/bin/xarch-fsim
OD_BIN      := tools/bin/xarch-objdump
OS_SRCS     := os/boot.s os/csr.s os/trap.s os/user.s os/syscall.s os/kernel.c
OS_ELF      := os/kernel.elf
OS_LOG_DIR  := logs/os-run
SAN_CFLAGS  := -std=c17 -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=undefined

help:
	@echo "xarch toolchain / xarch-os"
	@echo
	@printf '  %-16s %s\n' "make" "构建全部工具到 tools/bin/"
	@printf '  %-16s %s\n' "make test" "11 个测试套件，日志写入 logs/"
	@printf '  %-16s %s\n' "make full-test" "全体量：11 套件 + 18 样例 + RVC/OS 专项"
	@printf '  %-16s %s\n' "make fsim-test" "只跑 xarch-fsim 官方套件"
	@printf '  %-16s %s\n' "make os-test" "xarch-os 独立测试（控制台/FS/U模式/抢占/PMP）"
	@printf '  %-16s %s\n' "make robustness-test" "截断/损坏 ELF 输入健壮性测试"
	@printf '  %-16s %s\n' "make fuzz-elf" "ELF 变异 fuzz（100 样本 × 4 工具）"
	@printf '  %-16s %s\n' "make diff-gcc" "宿主 GCC 语义差分（5 个样例）"
	@printf '  %-16s %s\n' "make check" "全量门禁：构建+test+full+os+robustness+fuzz+diff+sanitize"
	@printf '  %-16s %s\n' "make sanitize" "以 ASan+UBSan 重新构建全部工具"
	@printf '  %-16s %s\n' "make sanitize-test" "sanitizer 构建 + 11 个测试套件（ASan + UBSan 严格模式）"
	@printf '  %-16s %s\n' "make os" "构建 os/kernel.elf"
	@printf '  %-16s %s\n' "make os-run" "构建并以脚本输入运行 OS（help/ver/halt）"
	@printf '  %-16s %s\n' "make os-preempt" "运行 U 模式定时抢占演示"
	@printf '  %-16s %s\n' "make os-pmp" "运行 U 模式 PMP 隔离演示"
	@printf '  %-16s %s\n' "make os-console" "交互式运行 OS 控制台"
	@printf '  %-16s %s\n' "make os-disasm" "输出 OS 内核反汇编到 logs/os-run/"
	@printf '  %-16s %s\n' "make isa-table" "重新生成指令表"
	@printf '  %-16s %s\n' "make isa-table-check" "校验指令表"
	@printf '  %-16s %s\n' "make clean" "删除工具与 os/kernel.elf（保留 logs/）"
	@printf '  %-16s %s\n' "make clean-logs" "删除 logs/"
	@printf '  %-16s %s\n' "make distclean" "clean + clean-logs"

isa-table:
	python3 scripts/gen-isa-table.py

isa-table-check:
	python3 scripts/gen-isa-table.py --check

all:
	$(MAKE) -C tools/xarch-refenc
	$(MAKE) -C tools/xarch-as
	$(MAKE) -C tools/xarch-ar
	$(MAKE) -C tools/xarch-ld
	$(MAKE) -C tools/xarch-sim
	$(MAKE) -C tools/xarch-fsim
	$(MAKE) -C tools/xarch-cc1
	$(MAKE) -C tools/xarch-gcc
	$(MAKE) -C tools/xarch-objdump
	$(MAKE) -C tools/xarch-readelf

test: all
	./scripts/run-tests.sh

# 全量测试 + 全部样例/专项中间产物归档（logs/）
full-test: all
	./scripts/run-full-tests.sh

# 只跑全系统模拟器官方套件
fsim-test:
	$(MAKE) -C tools/xarch-fsim test

os-test: all
	bash ./scripts/run-os-tests.sh

# 截断/损坏 ELF 的输入健壮性测试（日志写入 logs/robustness/）
robustness-test: all
	bash ./scripts/run-robustness-tests.sh

# ELF 变异 fuzz：确定性变异 ELF/.o，要求工具不崩溃、不 hang、无 sanitizer 报告
fuzz-elf: all
	python3 ./scripts/run-fuzz-elf.py --count 100

# 宿主 GCC 语义差分：tests/diff-gcc/*.c 的输出与退出码对比
diff-gcc: all
	bash ./scripts/run-diff-gcc.sh

# 全量门禁：构建 + test + full-test + os-test + robustness-test +
# fuzz-elf + diff-gcc + sanitize-test，最后恢复普通构建；
# 汇总写入 logs/ALL-CHECKS.txt。
check:
	bash ./scripts/run-all-checks.sh

# ---------------- sanitizer ----------------
# 用 CFLAGS 覆盖优化/检测选项；-I../common 已固定在对应
# 编译规则内，不会被这里的覆盖丢失。
sanitize:
	ASAN_OPTIONS=detect_leaks=0 $(MAKE) clean
	ASAN_OPTIONS=detect_leaks=0 $(MAKE) -j4 CFLAGS='$(SAN_CFLAGS)'

sanitize-test: sanitize
	ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 \
	    ./scripts/run-tests.sh

# ---------------- xarch-os ----------------

os: all
	$(CC_BIN) -g -nostdlib -nostartfiles $(OS_SRCS) -o $(OS_ELF)

os-run: os
	@mkdir -p $(OS_LOG_DIR)
	printf 'help\necho os-run\nver\nhalt\n' | \
	    $(FSIM_BIN) --stats --oslog $(OS_LOG_DIR)/os-run.oslog --console $(OS_ELF)

os-preempt: os
	@mkdir -p $(OS_LOG_DIR)
	printf 'preempt\nver\nhalt\n' | \
	    $(FSIM_BIN) --stats --oslog $(OS_LOG_DIR)/preempt.oslog --console $(OS_ELF)

os-pmp: os
	@mkdir -p $(OS_LOG_DIR)
	printf 'pmp\nver\nhalt\n' | \
	    $(FSIM_BIN) --stats --oslog $(OS_LOG_DIR)/pmp.oslog --console $(OS_ELF)

os-console: os
	@mkdir -p $(OS_LOG_DIR)
	$(FSIM_BIN) --stats --oslog $(OS_LOG_DIR)/console.oslog --console $(OS_ELF)

os-disasm: os
	@mkdir -p $(OS_LOG_DIR)
	$(OD_BIN) -d -S $(OS_ELF) > $(OS_LOG_DIR)/kernel.disasm.txt

# ---------------- 清理 ----------------

clean-logs:
	rm -rf logs

clean:
	$(MAKE) -C tools/xarch-refenc clean
	$(MAKE) -C tools/xarch-as clean
	$(MAKE) -C tools/xarch-ar clean
	$(MAKE) -C tools/xarch-ld clean
	$(MAKE) -C tools/xarch-sim clean
	$(MAKE) -C tools/xarch-fsim clean
	$(MAKE) -C tools/xarch-cc1 clean
	$(MAKE) -C tools/xarch-gcc clean
	$(MAKE) -C tools/xarch-objdump clean
	$(MAKE) -C tools/xarch-readelf clean
	rm -f os/kernel.elf

distclean: clean clean-logs
