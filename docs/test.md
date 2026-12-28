# MoteOS v2 验证记录

## 在根目录复现

Windows 使用 MinGW GCC、CMake、Ninja 和 Python 3。交叉脚本依赖 Arm GCC、RV32 GCC、配套 binutils 和 qemu-system-arm。本机安装的 RV 前缀见下方，CI 使用 riscv-none-elf-。

```sh
cmake -S . -B build-v2 -G Ninja -DCMAKE_C_COMPILER=gcc
cmake --build build-v2 --target check
python tests/cross.py --rv riscv32-pico-elf-
```

第三条命令执行核心矩阵、CH 桩、最小链接和两项 QEMU。要包括真实 SDK，加上以下三个参数组。目录可以合并，本机在 build-v2 内展开头和所需源码。所有目标的段、符号、反汇编、栈用量和链接映射保存在 build-cross。重新测量时先核对工具版本，字节数随编译器和 SDK 变化。

- `--wch` 指向 WCH Core、Peripheral/inc、Peripheral/src、Debug 和示例用户头目录。需要 core_riscv.c、system_ch32v00x.c 与 ch32v00x_rcc.c。
- `--st` 和 `--f0` 各自指向 CMSIS Core/Include、对应器件包 Include 与 Source/Templates，包含 system 源。
- [CI](../.github/workflows/build.yml)给出使用的上游版本和参数。实际取用的版本如下。仓库内不分发厂商库。

```text
/tmp/cmsis5 55b19837f5703e418ca37894d5745b1dc05e4c91
/tmp/cmsis-f1 c8e9a4a4f16b6d2cb2a2083cbe5161025280fb22
/tmp/ch32v003 2ac68039c911e0313e2625811b631a8e9e55b9c0
cmsis-device-f0 v2.3.7
```

全矩阵本机命令如下。本次已将对应的头文件与所需设备源文件分别放在两个被忽略的临时目录。WCH 源码与内核编译选项分别来自脚本的 vendor 和 compile_one 函数。SDK 与板级 C 文件可重定位链接，CI 在 Linux 上使用独立的目录布局。

```sh
python tests/cross.py --rv riscv32-pico-elf- --wch build-v2/sdk --st build-v2/st --f0 build-v2/st
```

## 主机与独立模型

本次使用 MinGW GCC 16.2、Clang 23.1。C99 禁用语言扩展，-Wall -Wextra -Werror -pedantic -Wvla。Ninja 的 check 目标包含 17 项。7 个内核配置复用同一 API 测试，6 个非法配置要求编译拒绝，1 项 Host 点灯，1 项 RV32E 样本 ABI 运算对照，以及 1 MHz 和 48 MHz 两个时钟模型。默认 16/8、开启断言、255/16、1/1、关邮箱、长睡开关和 3/4 无邮箱都运行。另用 CMake 测量 ASan + UBSan、覆盖率并运行 cppcheck。另有 5 组无效时钟、最短余拍和向量配置由交叉脚本验证编译器拒绝。

- 默认、最大配置分别额外运行 20、10 个种子。每个进程先用 1、2、3，再读 MOTE_TEST_SEED。每个种子 4000 步，独立线性 FIFO 模型逐条对照，最外层解锁点可插入模拟 ISR。确定性用例还检验同槽重设、截止为全一、满队先试后出、钩子同箱重投、计数回绕、短缓冲重取、漏取锁存、单步重入和静止恢复。
- [计数模型](../tests/clock/model.c)运行生产版端口。以独立累计周期数比较余数和毫秒，单次标志过窗有负例。测试在两次读间跨界、IRQ 先行、重复服务、早醒、零增量和连续 4000 轮随机段。48 MHz 使用真实 24 位限幅。计数模型中的 64 位参考值只在宿主测试里使用。
- 交叉脚本对 stm32vldiscovery、cortex-m3 编译向量和启动代码，60 s 超时。固定拍 24 MHz 折算，tickless 冒烟使用 24 kHz 加速换算。两次均输出 QEMU_PASS，要求 3 次触发，逻辑时刻 3000..4000 ms，零丢弃。24 kHz 下 1000 ms 只需 24000 周期，分段由上面的独立模型验证。

**结果**。正常构建、Clang 地址与未定义行为消毒构建各 17/17 通过。gcovr 排除 tests 和构建目录，含 Host 点灯例程。行 402/418（96.2%），函数 50/52，分支 238/281。cppcheck 的 warning、performance、portability 检查通过，CI 沿用行覆盖率 85% 门槛。

## 默认预算

所有数字按字节，交叉编译使用 -std=c99 -Os -ffreestanding -fstack-usage，告警与 Host 相同。ARM 使用 Thumb，RV32 使用压缩指令与 zicsr、zifencei。单独的厂商源采用 gnu99，公共头、内核、端口和例程按严格 C99 编译。测量时关闭 LTO。stub 仅校验交叉编译和寄存器布局，用 SDK 行评估 WCH 真实成本。

```text
arm-none-eabi-gcc (GNU Tools for STM32 14.3.rel1.20251027-0700) 14.3.1 20250623
riscv32-pico-elf-gcc (ga690b2cf8) 16.1.0
```

| 目标 | 内核代码与只读数据 | 距 2560 | 固定拍端口 | tickless 端口 | 核心最大单帧 | 固定端口最大单帧 |
|---|---:|---:|---:|---:|---|---|
| ch32v | 2454 | 106 | 384 | 594 | 64 (schedule) | 64 (SysTick_Handler) |
| cm0plus | 1988 | 572 | 264 | 472 | 48 (schedule) | 16 (mote_unbind) |
| cm3 | 1894 | 666 | 216 | 380 | 56 (mote_poll) | 8 (mote_unbind) |
| sdk-ec | 2546 | 14 | 436 | 704 | 36 (schedule) | 40 (SysTick_Handler) |
| sdk-imc | 2454 | 106 | 460 | 664 | 64 (schedule) | 64 (SysTick_Handler) |

cm0plus 和 cm3 各自对应 Cortex-M0+ 与 M3，ch32v 使用桩。sdk-imc 使用 WCH 头和 RV32IMC/ILP32。sdk-ec 使用相同 SDK 和 RV32EC/ILP32E。默认内核包含邮箱和所有 API。固定拍端口独立要求小于 512 B。使用 tickless 时，SDK IMC、EC 端口相对 512 B 分别多 152、192 B。最大配置是容量压测，255 项队列、16 槽、断言开启，RAM 已超出 2 KB 器件范围。

**RAM**。footprint 对象放一个实例，默认 308 B，其中队列 128、槽表 128、其他含对齐共 52。移植向量指针另需 4 B，合计 312 B。最大配置实例 2348 B。32 位目标的只读事件表每项 12 B，关闭邮箱时 8 B。每个邮箱另付 24 B 描述符、depth 个长度字节和 depth × width 数据。板级 map 决定常量是否占 RAM。应用借用参数、外设栈和中断现场另计。

**栈**。上表取 .su 静态单函数最大值。主循环 → poll → 计划处理 → 入队，处理器在锁外另调应用代码；wait → rearm → sync，时基 ISR → sync。分别累加每条实际嵌套链的栈帧，再叠加中断现场、SDK WFE、库函数、钩子/处理器以及更高优先级 IRQ。M0+ 的周期取余可能调用 __aeabi_uidivmod，E 目标会调用 __mulsi3、__umodsi3 与 __udivsi3。nm 和 objdump 检查未发现堆符号或 64 位除法、取余辅助调用。应用栈高水位仍须填充法测量。

## 链接样本

| ELF | 代码 | 常量 | 初值 | 零初始化 | Flash | RAM |
|---|---:|---:|---:|---:|---:|---:|
| cm0plus-fixed.elf | 2612 | 12 | 0 | 312 | 2624 | 312 |
| cm3-fixed.elf | 2190 | 12 | 0 | 312 | 2202 | 312 |
| stm32f103.elf | 2618 | 36 | 28 | 376 | 2682 | 404 |
| ch32v-fixed.elf | 2556 | 12 | 0 | 312 | 2568 | 312 |
| stm32f030.elf | 2772 | 28 | 4 | 312 | 2804 | 316 |
| sdk-imc-ch32v003.elf | 3454 | 36 | 28 | 376 | 3518 | 404 |
| sdk-imc-ch32v003_lowpower.elf | 3660 | 208 | 4 | 316 | 3872 | 320 |
| sdk-ec-ch32v003.elf | 3630 | 36 | 28 | 376 | 3694 | 404 |
| sdk-ec-ch32v003_lowpower.elf | 3878 | 208 | 4 | 316 | 4090 | 320 |
| qemu-fixed.elf | 2468 | 0 | 0 | 316 | 2468 | 316 |
| qemu-tickless.elf | 2628 | 0 | 0 | 316 | 2628 | 316 |

代码合并 text、向量和 WFE 高代码段，Flash 计入常量和有初值数据的装载成本，RAM 为 data + bss，包含小数据段。固定拍 footprint 以 main 为入口、保留完整内核、端口和一个事件表，链接 32 位辅助库。RV 链接器会缩短跳转。板级示例用真实 SDK 解析符号、保留 IRQ，并启用段回收。其链接结果只用于检查依赖和体积。上板需厂商启动、向量、板级脚本、存储布局和相应 ABI。QEMU 行含实际仿真向量和初始化。链接样例的总量可能超过内核单对象门槛。

CH32V003 采用 E 寄存器集。IMC 行用于复核旧 CI 参数。RV 工具链默认 libgcc 在 E 链接时报 I/E ISA 冲突，因此 EC 检查样本只链接[三个 32 位辅助函数](../tests/rv32e/arithmetic.c)，Host 比较 10000 对输入，包含零除数和最高位。板级宜用配套 ilp32e 运行库并重新测量。例程 SDK 汇编、启动和板厂中断 ABI 没有在真实芯片运行。

## 对象明细

各行从 size -A 汇总，列顺序为对象、代码、常量、初值和零初始化。fixed 为默认，tickless 只开启长睡，max 为 255/16 并开启断言。fixed 和 tickless 的裸端口矩阵采用 48 MHz，STM32F103 例程采用 72 MHz，F030 为 8 MHz。真实 SDK 选项只在提供目录后生效。

```text
cm0plus-fixed-mote.o 1988 0 0 0
cm0plus-fixed-mote_port.o 264 0 0 4
cm0plus-fixed-footprint.o 78 12 0 308
cm0plus-tickless-mote.o 1988 0 0 0
cm0plus-tickless-mote_port.o 472 0 0 4
cm0plus-tickless-footprint.o 78 12 0 308
cm0plus-max-mote.o 2072 0 0 0
cm0plus-max-mote_port.o 268 0 0 4
cm0plus-max-footprint.o 78 12 0 2348
cm3-fixed-mote.o 1894 0 0 0
cm3-fixed-mote_port.o 216 0 0 4
cm3-fixed-footprint.o 78 12 0 308
cm3-tickless-mote.o 1894 0 0 0
cm3-tickless-mote_port.o 380 0 0 4
cm3-tickless-footprint.o 78 12 0 308
cm3-max-mote.o 1930 0 0 0
cm3-max-mote_port.o 220 0 0 4
cm3-max-footprint.o 78 12 0 2348
stm32f103.o 332 36 24 372
cortex-m3-system_stm32f1xx.o 86 24 4 0
stm32f103-port.o 388 0 0 4
ch32v-fixed-mote.o 2454 0 0 0
ch32v-fixed-mote_port.o 384 0 0 4
ch32v-fixed-footprint.o 102 12 0 308
ch32v-tickless-mote.o 2454 0 0 0
ch32v-tickless-mote_port.o 594 0 0 4
ch32v-tickless-footprint.o 102 12 0 308
ch32v-max-mote.o 2598 0 0 0
ch32v-max-mote_port.o 386 0 0 4
ch32v-max-footprint.o 106 12 0 2348
stm32f030-mote.o 1988 0 0 0
stm32f030-mote_port.o 264 0 0 4
stm32f030-main.o 146 12 0 308
cortex-m0-system_stm32f0xx.o 94 24 4 0
sdk-imc-fixed-mote.o 2454 0 0 0
sdk-imc-fixed-mote_port.o 460 0 0 4
sdk-imc-fixed-footprint.o 102 12 0 308
sdk-imc-tickless-mote.o 2454 0 0 0
sdk-imc-tickless-mote_port.o 664 0 0 4
sdk-imc-tickless-footprint.o 102 12 0 308
sdk-imc-max-mote.o 2598 0 0 0
sdk-imc-max-mote_port.o 462 0 0 4
sdk-imc-max-footprint.o 106 12 0 2348
rv32imc_zicsr_zifencei-system_ch32v00x.o 376 16 4 0
rv32imc_zicsr_zifencei-core_riscv.o 110 0 0 0
rv32imc_zicsr_zifencei-ch32v00x_rcc.o 802 36 0 0
imc-ch32v003.o 454 36 24 372
imc-ch32v003_lowpower.o 712 202 0 312
imc-quiet.o 620 194 0 96
sdk-ec-fixed-mote.o 2546 0 0 0
sdk-ec-fixed-mote_port.o 436 0 0 4
sdk-ec-fixed-footprint.o 102 12 0 308
sdk-ec-tickless-mote.o 2546 0 0 0
sdk-ec-tickless-mote_port.o 704 0 0 4
sdk-ec-tickless-footprint.o 102 12 0 308
sdk-ec-max-mote.o 2678 0 0 0
sdk-ec-max-mote_port.o 438 0 0 4
sdk-ec-max-footprint.o 106 12 0 2348
rv32ec_zicsr_zifencei-system_ch32v00x.o 400 16 4 0
rv32ec_zicsr_zifencei-core_riscv.o 110 0 0 0
rv32ec_zicsr_zifencei-ch32v00x_rcc.o 824 36 0 0
ilp32e.o 96 0 0 0
ec-ch32v003.o 440 36 24 372
ec-ch32v003_lowpower.o 752 202 0 312
ec-quiet.o 658 194 0 96
qemu-fixed-mote.o 1894 0 0 0
qemu-fixed-mote_port.o 216 0 0 4
qemu-fixed-startup.o 132 0 0 0
qemu-fixed-main.o 188 34 0 312
qemu-tickless-mote.o 1894 0 0 0
qemu-tickless-mote_port.o 376 0 0 4
qemu-tickless-startup.o 132 0 0 0
qemu-tickless-main.o 188 34 0 312
```

## 待上板

- 在 2 KB 工程测启动并发峰值、满队未命中替换、满槽 16 次选取、255 B 拷贝、周期取余、串口突发和最深中断嵌套。记录最长关中断区间、栈余量和丢弃曲线。
- 对 V003 核查 WFE 唤醒、向量跳转、SDK 高代码复制、GPIO 边沿早醒、重复进入睡眠和保留周期。测重装间隙上界并给出板级最短余拍。
- 按[测流例程](../examples/ch32v003_lowpower/README.md)比较固定拍和长拍，用外部参考时钟测累计误差。CIU32F003 还缺对应标准库与启动工程。
