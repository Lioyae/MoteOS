启用 Tickless 浅睡与 CH32V003 功耗实测
==========================================================

本指南说明如何在工程中开启 :c:macro:`MOTE_TICKLESS` 、校准板级最短服务窗口 :c:macro:`MOTE_MIN_CYCLES` ，以及如何在 CH32V003 开发板上完成波形确认、静默电流实测与外部早醒相位验证。关于 tickless 周期换算与误差上界的原理推导，参见 :doc:`/explanation/time_and_tickless` 。

开启 MOTE_TICKLESS 并核对分段上限
------------------------------------------------

默认构建使用固定 1 ms 节拍（ ``MOTE_TICKLESS=0`` ）。启用长拍浅睡按以下步骤操作：

1. 在全工程编译选项中统一加入 ``-DMOTE_TICKLESS=1`` 和正确的 ``-DMOTE_HZ=<频率>u`` ，然后清空构建目录全量重编。
2. 核对目标端口的硬件计数器最大周期数 :c:macro:`MOTE_MAX_CYCLES` 和单次可装载毫秒上限 ``CAP`` 。 ``moteos/port/mote_port.c`` 按以下公式在编译期计算 ``CAP`` ：

.. code-block:: c

   CYCLES     = MOTE_HZ / 1000u
   SAFE_LIMIT = (UINT32_MAX - CYCLES) / 2u
   LIMIT      = min(MOTE_MAX_CYCLES, SAFE_LIMIT)
   CAP        = LIMIT / CYCLES

当剩余睡眠时间超过 ``CAP`` 或当前没有任何未来定时计划时，内核自动将浅睡切分为不超过 ``CAP`` 毫秒的连续段落，从而持续维护 ``m->now`` 。不同架构的典型上限如下：

.. list-table:: 典型芯片在 48 MHz 下的单段睡眠上限
   :header-rows: 1
   :widths: 22 24 22 32

   * - 端口
     - :c:macro:`MOTE_MAX_CYCLES`
     - ``LIMIT`` （48 MHz）
     - 单段上限 ``CAP``
   * - ``cm0plus`` / ``cm3``
     - ``16777216u`` （24 位 ``LOAD`` ）
     - ``16777216``
     - ``349`` ms（350 ms 拆为两段）
   * - ``ch32v`` （CH32V003）
     - ``UINT32_MAX`` （32 位 ``CNT`` / ``CMP`` ）
     - ``2147459647``
     - ``44738`` ms（约 44.7 s）

如果你将 tickless 移植到 CH32V003 以外的其他 WCH 器件，先核查器件头文件中的 SysTick 位宽与自动重载行为，确认 :c:macro:`MOTE_MAX_CYCLES` 不大于实际硬件计数器最大值。

按实板延迟校准 MOTE_MIN_CYCLES
----------------------------------------------

``moteos/port/mote_port.c`` 将 :c:macro:`MOTE_MIN_CYCLES` 默认设为 ``2u`` ，并在编译期强制要求 ``2 <= MOTE_MIN_CYCLES <= CYCLES`` 。默认值 ``2u`` 只满足硬件寄存器装载编码（ ``cycles - 1`` 不下溢），不代表真实开发板的安全余量。

在进入浅睡前， ``arm_sleep()`` 按 ``cycles = ms * CYCLES - m->clock.fraction`` 计算本段周期数。如果 ``cycles < MOTE_MIN_CYCLES`` ，端口放弃本次长睡，直接装回完整的一拍 ``CYCLES`` （1 ms）并返回前台。

按以下步骤为目标板确定合适的 :c:macro:`MOTE_MIN_CYCLES` ：

1. 用逻辑分析仪或周期计数器测出当前工程最坏情况下的 ISR 服务延迟，加上停表与重装定时器的盲区耗时，记为总周期数 ``G`` 。
2. 在编译选项中设置 ``-DMOTE_MIN_CYCLES=<值>`` ，使其大于实测的 ``G`` 并留出安全余量，同时保持不大于 ``CYCLES`` 。
3. 避免将 :c:macro:`MOTE_MIN_CYCLES` 设得过大。阈值过高会频繁取消短剩余时间的浅睡并退回固定拍，增加唤醒次数与定时抖动。

构建与运行 CH32V003 低功耗例程
----------------------------------------

仓库在 ``examples/ch32v003_lowpower/main.c`` 提供了完整的 CH32V003 间歇唤醒与测流例程，使用说明见 ``examples/ch32v003_lowpower/README.md`` 。该例程在文件顶部通过 ``#error`` 强制校验 ``MOTE_TICKLESS == 1`` 和 ``MOTE_HZ == 48000000u`` 。

编译准备
~~~~~~~~

1. 选择 ``moteos/port/ch32v`` 端口目录，接入 ``moteos/src/mote.c`` 、 ``moteos/port/mote_port.c`` 和 ``examples/ch32v003_lowpower/main.c`` 。
2. 加入 WCH SDK 源文件 ``core_riscv.c`` 、 ``system_ch32v00x.c`` 、 ``ch32v00x_rcc.c`` 以及启动文件与链接脚本。
3. 以 ``-std=c99`` 编译内核、端口与应用源码，以 ``-std=gnu99`` 单独编译 WCH 厂商源文件。确认 SDK 系统时钟配置为 48 MHz，与 ``MOTE_HZ=48000000u`` 一致。

按实验阶段选择下面两种配置之一进行构建与烧录：

.. list-table:: CH32V003 低功耗例程的两种工程配置
   :header-rows: 1
   :widths: 16 44 40

   * - 阶段
     - 编译宏定义
     - 行为与观测目标
   * - 诊断模式（默认）
     - ``-DMOTE_TICKLESS=1 -DMOTE_HZ=48000000u`` （默认 ``DEMO_WAKE_PERIOD_MS=2000u`` 、 ``DEMO_MARKER_ENABLE=1`` 、 ``DEMO_LED_DEBUG_ENABLE=1`` ，要求 ``MOTE_SLOTS >= 2`` ）
     - 槽 0 每 2000 ms 触发 ``EVT_WAKE`` （策略 :c:enumerator:`MOTE_DROP` ），拉高 PC1 并点亮低有效 PC0 LED；槽 1 用 :c:func:`mote_once` 在 10 ms 后触发 ``EVT_CLEAR`` （策略 :c:enumerator:`MOTE_RETRY` ）拉低 PC1 并灭灯。用于示波器核对唤醒间隔与波形。
   * - 静默测流模式
     - ``-DMOTE_TICKLESS=1 -DMOTE_HZ=48000000u -DDEMO_MARKER_ENABLE=0 -DDEMO_LED_DEBUG_ENABLE=0 -DMOTE_QUEUE=4 -DMOTE_SLOTS=1 -DMOTE_MAIL=0``
     - 关闭 PC1 标记、PC0 指示灯和 10 ms 额外唤醒，缩小队列与槽表并关闭邮箱，启动横幅后同时关闭 GPIOC、GPIOD 与 USART1 时钟。用于测量芯片供电支路平均电流。

如需调整唤醒周期，通过 ``-DDEMO_WAKE_PERIOD_MS=<毫秒>u`` 覆盖默认值。注意在诊断模式下，10 ms 脉冲会带来一次额外的槽 1 唤醒，因此不得在诊断模式下读取最终静默电流。

核对启动横幅、引脚静默与 WCH WFE 启动条件
--------------------------------------------------

例程启动后会按以下顺序从调试输出切换到低功耗运行状态：

1. ``gpio_uart_init()`` 使能 GPIOC、GPIOD 和 USART1 时钟，将 PC0 初始化为推挽高电平（低有效 LED 熄灭）、PC1 初始化为推挽低电平，将 PD5（TX）与 PD6（RX）配置为 115200 bps 串口。
2. ``main()`` 通过 USART1 打印一次性启动横幅，输出当前 ``wake_ms`` 、 ``marker_pc1`` 和 ``led_debug`` 配置值。
3. ``quiet_pins_after_boot()`` 轮询等待 ``USART1->STATR & USART_STATR_TC`` 置位，确保横幅最后一个字节的停止位已完全移出。随后写入 ``USART1->CTLR1 = 0`` 并清除 ``RCC->APB2PCENR`` 中的 ``RCC_APB2Periph_USART1`` 位以关闭串口时钟。
4. ``quiet_pins_after_boot()`` 将 PD5 和 PD6 在 ``GPIOD->CFGLR`` 中清零为模拟输入，消除串口引脚的输入偏置或漏电。在静默测流模式下，同步将 PC0、PC1 设为模拟输入，并关闭 ``RCC_APB2Periph_GPIOC`` 与 ``RCC_APB2Periph_GPIOD`` 时钟。
5. ``main()`` 核对 ``SystemCoreClock == MOTE_HZ`` 后依次调用 :c:func:`mote_init` 、 :c:func:`mote_every` 、 :c:func:`mote_bind` ，再调用 ``NVIC_EnableIRQ(SysTick_IRQn)`` 并进入 :c:func:`mote_loop` 。

在 CH32V003 上执行浅睡等待时，必须核对以下两项启动文件与寄存器条件：

- **完成 .highcode 段搬移** 。WCH SDK 将 ``_WFE_()`` 放在 ``.highcode`` 段内以在 RAM 中执行。启动汇编与链接脚本必须在进入 ``main()`` 之前将 ``.highcode`` 从 Flash 复制到 RAM。遗漏搬移会导致首次进入 :c:func:`mote_wait` 时跳转到未初始化 RAM 并触发异常。
- **保持深睡位关闭** 。 ``moteos/port/ch32v/mote_port.h`` 中的 ``timer_wait()`` 会检查 ``NVIC->SCTLR`` 的 bit 2（ ``SLEEPDEEP`` ）。只有在 bit 2 为 ``0`` 时，端口才会临时置位 bit 4（ ``SEVONPEND`` ）、调用 ``WFItoWFE()`` 和 ``_WFE_()`` 并在唤醒后恢复原 ``SCTLR`` 。开启深睡会停止 SysTick 时钟并跳过该等待路径。如果所用 SDK 未定义 ``_WFE_`` 宏，端口会退回到 ``__WFI()`` 后立即重新关中断的兼容路径。

对比固定拍基线与验证外部早醒相位
--------------------------------

完成诊断模式波形确认后，按以下步骤测量功耗收益并验证早醒精度：

1. **搭建固定拍对照组** 。使用相同的物理开发板、电源和静默应用宏（ ``DEMO_MARKER_ENABLE=0`` 、 ``DEMO_LED_DEBUG_ENABLE=0`` 、 ``MOTE_QUEUE=4`` 、 ``MOTE_SLOTS=1`` 、 ``MOTE_MAIL=0`` ），另建固定拍工程，传入 ``-DMOTE_TICKLESS=0`` 并移除 ``examples/ch32v003_lowpower/main.c`` 顶部对 ``MOTE_TICKLESS`` 的 ``#error`` 检查。
2. **消除外部测量干扰** 。烧录完成后断开 SWIO 调试器和 USB 转串口线，避免调试探针上拉电流或保持调试时钟处于活动状态。通过串联电流表或功率分析仪直接采集芯片 VDD 供电支路的平均电流。
3. **记录完整实验条件** 。与平均电流结果一起记录芯片主频、未使用引脚状态、供电电压、环境温度、积分测量窗口时长以及调试器断开状态。仓库内早期版本的电流数据对应旧固件，请以当前版本实测结果为准。
4. **验证外部 GPIO 边沿早醒** 。在开启诊断标记或外接参考时钟的条件下，在 2000 ms 睡眠中途通过外部引脚边沿中断提前唤醒芯片。核对以下两项现象：

   - 中断返回前台后，端口立即停止长拍、调用 :c:func:`mote_sync` 结算已过周期，并在事件处理完毕后按剩余时间重新进入浅睡。
   - 下一次 PC1 定时脉冲的绝对相位仍对齐初始 ``DEMO_WAKE_PERIOD_MS`` 周期网格。连续多次外部早醒后，对比外部参考时钟统计累计漂移量，确认落在重装盲区允许的误差边界内。
