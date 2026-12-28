# MoteOS v2

面向 2 KB RAM、16 KB Flash 级单片机的 C99 协作式事件内核。中断投递，前台一次执行一个处理器。事件、延时、周期工作和邮箱通知共用一个 FIFO。应用静态分配每个实例，使用同一个前台栈。

默认 16 项队列、8 个定时槽、开启邮箱、固定 1 ms 拍。32 位交叉构建测得实例和向量绑定共 **312 B**。Cortex-M0+ 的内核为 **1988 B**，RV32IMC 为 **2454 B**，RV32EC 为 **2546 B**。端口、应用、运行库和最大配置的成本见[测量报告](docs/test.md)。

## 在 Windows 上跑起来

从仓库根目录打开 Git Bash 或 PowerShell，使用 MinGW GCC、CMake 和 Ninja。

```sh
cmake -S . -B build-v2 -G Ninja -DCMAKE_C_COMPILER=gcc
cmake --build build-v2 --target check
```

运行 [Host 点灯](examples/host/main.c) 可以看到四次翻转。执行 `./build-v2/blink.exe`，模拟时钟依次走到 500、1000、1500、2000 ms，全程无需真实等待。

## 第一个板级程序

[STM32F030 示例](examples/stm32f030/main.c) 用一个周期槽让 PA5 每 500 ms 翻转。复位时钟为 8 MHz，整个工程定义 `MOTE_HZ=8000000u`。先编译 [内核](moteos/src/mote.c) 和 [SysTick 端口](moteos/port/mote_port.c)，加入 `moteos/include`、`moteos/port`、`moteos/port/cm0plus` 和器件头目录。

1. 在静止状态调用 `mote_init`，给出实例、只读表、项数和初始毫秒。
2. 用 `mote_every` 把槽 0 分给 LED。时间到了只产生一条事件，处理器在前台执行。
3. 调用 `mote_bind` 接管 SysTick，进入 `mote_loop`。中断不直接运行 LED 逻辑。

## 按需求查阅

- [事件、定时、满队与邮箱](docs/usage.md)涵盖返回值、生命周期和 ISR 边界。
- [旧版审计与迁移表](docs/architecture.md)解释任务层、外挂定时器和延时事件的合并。
- [移植指南](docs/porting.md)说明时钟设置、自有向量、早醒和实板验收。
- [CH32V003 低功耗示例](examples/ch32v003_lowpower/README.md)提供带观测脉冲和静默两种构建。
- [测试和体积](docs/test.md)记录编译参数、工具版本和 QEMU 复现方法。

v2 需要重新编译内核、端口和应用。旧工程从[迁移表](docs/architecture.md)开始。许可见 [LICENSE](LICENSE)。
