移植到新芯片或自定义硬件定时器
==============================

本指南说明如何将 MoteOS v2 接入新的 MCU 工程、复用已有中断向量、安全停机或变频，以及如何基于自定义硬件定时器实现移植层。关于内核状态机与临界区设计的背景原理，参见 :doc:`/explanation/architecture_and_execution` 。

确定编译边界与构建参数
----------------------

裸机工程只编译内核源文件 ``moteos/src/mote.c`` 和通用时基驱动 ``moteos/port/mote_port.c`` 。主机仿真工程改用 ``moteos/port/host/host.c`` 替代 ``moteos/port/mote_port.c`` 。

配置包含目录时，同时加入以下三个路径：

1. ``moteos/include`` ，提供公共接口 ``mote.h`` 、配置头 ``mote_config.h`` 和静态分配头 ``mote_storage.h`` 。
2. ``moteos/port`` ，提供端口接口 ``mote_hal.h`` 和时基绑定头 ``mote_systick.h`` 。
3. 一个具体芯片端口目录（ ``moteos/port/cm0plus`` 、 ``moteos/port/cm3`` 、 ``moteos/port/ch32v`` 、 ``moteos/port/host`` 或自建目录）。

应用代码按需包含 ``mote_storage.h`` （静态定义 :c:type:`mote_t` 实例）和 ``mote_systick.h`` （调用 :c:func:`mote_bind` 、 :c:func:`mote_unbind` 或 :c:func:`mote_systick_irq` ）。在主机端口下，调用 :c:func:`mote_advance` 显式推进模拟时间，并用 :c:func:`mote_poll` 单步驱动。

下表列出内置端口与对应示例的前提条件：

.. list-table:: 内置端口与参考示例
   :header-rows: 1
   :widths: 16 14 70

   * - 目标平台
     - 端口目录
     - 参考示例与依赖前提
   * - STM32F030x6
     - ``cm0plus``
     - ``examples/stm32f030/main.c`` （PA5 点灯）。使用 Cortex-M0 指令集、8 MHz HSI，依赖 CMSIS Core 与 STM32F0 器件包。
   * - CIU32F003
     - ``cm0plus``
     - ``examples/ciu32f003/main.c`` （PB1、PB0、UART1）。依赖厂商标准外设库 ``ciu32f003_std.h`` ，使用板级 ``RCH_VALUE`` 。
   * - STM32F103
     - ``cm3``
     - ``examples/stm32f103/main.c`` （PC13、PC14、USART1）。依赖 CMSIS Core、STM32F1 器件包及 ``system_stm32f1xx.c`` ，需核对实际 HCLK。
   * - CH32V003
     - ``ch32v``
     - ``examples/ch32v003/main.c`` 与 ``examples/ch32v003_lowpower/main.c`` 。加入 WCH Core、Peripheral、用户头及板级时钟源码，并显式使能 ``SysTick_IRQn`` 。
   * - Host
     - ``host``
     - ``examples/host/main.c`` 。编译 ``moteos/port/host/host.c`` ，不编译 ``moteos/port/mote_port.c`` 。
   * - 自定义外设
     - 自建目录
     - 复制 ``moteos/port/mote_port_template.c`` 配合板级 ``mote_port.h`` ，仅编译自选实现。

.. warning::

   全工程所有翻译单元必须共享同一份 ``mote_config.h`` 和完全一致的 ``-D`` 宏定义。修改 :c:macro:`MOTE_QUEUE` 、 :c:macro:`MOTE_SLOTS` 或 :c:macro:`MOTE_MAIL` 会直接改变 :c:type:`mote_t` 与 :c:type:`mote_entry_t` 的内存布局（ABI 变更）。改动任一配置宏后，清空构建目录并全量重新编译。

编译 MoteOS 内核、端口与应用源码时，使用以下 GCC 参数：

.. code-block:: sh

   -std=c99 -Wall -Wextra -Werror -pedantic -Wvla -Os -ffreestanding

将厂商 SDK 头文件路径通过 ``-isystem`` 传入，避免厂商头文件中的扩展语法触发严格告警。如果目标平台是 CH32V003，WCH 独立运行库源文件（ ``core_riscv.c`` 、 ``system_ch32v00x.c`` 、 ``ch32v00x_rcc.c`` ）包含 GNU 内联汇编和 ``.highcode`` 属性，单独以 ``-std=gnu99`` 编译这些厂商源文件，内核与端口文件仍保持 ``-std=c99`` 。

板级启动与时钟交接清单
----------------------

在启动阶段按以下顺序完成硬件时钟初始化与 MoteOS 绑定：

1. 保持所有业务生产中断关闭。确认启动文件已配置好栈指针与系统时钟。
2. 调用板级时钟更新函数（如 STM32 上的 ``SystemInit()`` 与 ``SystemCoreClockUpdate()`` ，或 CIU32F003 例程中将 ``SystemCoreClock`` 设为 ``RCH_VALUE`` 的 ``clock_init()`` ）。在运行时校验 ``SystemCoreClock == MOTE_HZ`` 。
3. 核对全工程宏 :c:macro:`MOTE_HZ` 。该值必须不超过 ``0xffffffffu`` ，必须是 ``1000`` 的整数倍，且每毫秒周期数 ``CYCLES = MOTE_HZ / 1000`` 必须满足 ``2 <= CYCLES <= MOTE_MAX_CYCLES`` 。
4. 静态分配 :c:type:`mote_t` 实例与所需 :c:type:`mote_box_t` 缓冲区。调用 :c:func:`mote_init` 初始化实例，再调用 :c:func:`mote_every` 或 :c:func:`mote_once` 注册初始定时计划。
5. 调用 :c:func:`mote_bind` 传入实例地址。该函数会停止旧定时器、清除设备标志与挂起中断并装载第一拍。同一物理 SysTick 只能绑定一个实例，重复绑定会返回 :c:enumerator:`MOTE_BUSY` 。
6. 如果目标是 CH32V 芯片，在 :c:func:`mote_bind` 之后调用 ``NVIC_EnableIRQ(SysTick_IRQn)`` 使能 SysTick 中断线。Cortex-M 端口在写入 ``SYSTICK_CTRL = 7`` 时已使能内核异常，无需额外调用 NVIC。
7. 初始化外设并使能业务中断（例如 ``USART1_IRQn`` ），随后进入 :c:func:`mote_loop` 。
8. 核查链接生成的 ``.map`` 文件和最终中断向量表。确认 ``SysTick_Handler`` 指向 MoteOS 提供的强符号（或应用转发入口），而不是启动文件中的弱默认死循环。
9. 删除旧工程中残留的时基代码，包括自定义 tick 计数器、 ``SysTick_Config()`` 调用以及任何读取 ``SysTick->CTRL`` 中 ``COUNTFLAG`` 位的调试代码。读取 ``COUNTFLAG`` 会清除硬件回绕标志，导致内核漏记毫秒。

以下代码展示了典型 MCU 启动与交接流程（以 CH32V003 为例）：

.. code-block:: c

   int main(void)
   {
       SystemInit();
       if (SystemCoreClock != MOTE_HZ ||
           mote_init(&os, events, 3, 0) != MOTE_OK ||
           mote_every(&os, 0, EVT_LED, NULL, 500, MOTE_DROP) != MOTE_OK ||
           mote_every(&os, 1, EVT_HEART, NULL, 1000, MOTE_DROP) != MOTE_OK ||
           mote_bind(&os) != MOTE_OK) {
           for (;;) { }
       }
       NVIC_EnableIRQ(SysTick_IRQn);
       gpio_init();
       (void)mote_loop(&os);
       for (;;) { }
   }

编写业务外设 ISR 时，只在中断内完成最短操作。例如串口接收中断只读取数据寄存器并通过 :c:func:`mote_send` 写入专属邮箱，前台邮箱处理器每次调用 :c:func:`mote_receive` 取出一封消息。参考例程中的串口发送采用轮询 ``TXE`` 标志，量产高波特率场景应为发送等待设置上限或改用 TX 中断驱动。

复用已有 SysTick_Handler 或覆盖中断属性
--------------------------------------------------------

内置 ARM（ ``moteos/port/cortex.h`` ）和 WCH（ ``moteos/port/ch32v/mote_port.h`` ）端口默认将 :c:macro:`MOTE_VECTOR_ENABLE` 设为 ``1`` ，直接定义强符号 ``SysTick_Handler`` 覆盖启动文件的弱别名。遇到以下三种场景时，按需调整宏配置。

工程已有强定义的 SysTick_Handler
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

如果 HAL 库或既有工程已经定义了强符号 ``SysTick_Handler`` 且不能移除，按以下步骤转发中断：

1. 在全工程编译选项中定义 ``-DMOTE_VECTOR_ENABLE=0`` ，禁止 ``mote_port.c`` 生成 ``SysTick_Handler`` 。
2. 在工程唯一的 ``SysTick_Handler`` 内包含 ``mote_systick.h`` ，并在每次中断时调用一次 :c:func:`mote_systick_irq` 。

.. code-block:: c

   #include "mote_systick.h"

   void SysTick_Handler(void)
   {
       /* 保留既有板级统计或驱动钩子（不可读取 SysTick COUNTFLAG） */
       mote_systick_irq();
   }

厂商工具链要求专用中断属性
~~~~~~~~~~~~~~~~~~~~~~~~~~

当启动文件或厂商工具链要求特定中断 ABI（例如 WCH 硬件压栈快速中断）时，通过 :c:macro:`MOTE_VECTOR` 覆盖默认属性。WCH 端口默认定义如下：

.. code-block:: c

   #define MOTE_VECTOR __attribute__((interrupt("machine")))

若启动文件将 SysTick 路由到快速中断模式，在全工程编译选项中覆盖该宏，使函数序言与启动向量表 ABI 一致：

.. code-block:: sh

   -DMOTE_VECTOR='__attribute__((interrupt("WCH-Interrupt-fast")))'

适配其他 CH32V 系列芯片
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

``moteos/port/ch32v/mote_port.h`` 默认包含 ``<ch32v00x.h>`` 。如果要移植到其他 CH32V 系列芯片，在编译选项中覆盖 :c:macro:`MOTE_CH32_HEADER` ：

.. code-block:: sh

   -DMOTE_CH32_HEADER='<ch32v20x.h>'

编译前核对目标芯片头文件中的 ``SysTick->CTLR`` 、 ``SysTick->SR`` 、 ``SysTick->CNT`` 、 ``SysTick->CMP`` 位定义、计数器位宽（ :c:macro:`MOTE_MAX_CYCLES` ）和自动重载语义。不同系列寄存器的控制位可能与 CH32V003 不同。

安全停机、动态变频与切换实例
----------------------------

如果需要在运行期间停机、切换主频、重新初始化或更换绑定到物理 SysTick 的 :c:type:`mote_t` 实例，按以下顺序操作：

1. 禁止所有会向内核投递事件的生产者中断（如串口、外部中断、DMA），并等待当前正在执行的事件处理器退出。
2. 调用 :c:func:`mote_unbind` 。该操作在关中断状态下停止硬件定时器，调用一次 :c:func:`mote_sync` 完成末次时间入账，清除硬件和挂起中断标志，将实例的 ``clock.span`` 置零并解除全局路由指针。
3. 在未绑定状态下，该实例的硬件时间不再推进。此时可以安全调整锁相环与总线分频，或对静止实例再次调用 :c:func:`mote_init` 。
4. 如果调整了系统频率，确认新频率与当前编译配置 :c:macro:`MOTE_HZ` 匹配（若需要运行时可变频，改用自定义端口自行处理分频与换算）。
5. 对目标实例调用 :c:func:`mote_bind` 重新装载首拍。CH32V 平台同步确认 ``SysTick_IRQn`` 使能状态，最后重新打开业务生产者中断。

从零编写自定义硬件定时器 HAL 端口
--------------------------------------

当目标芯片没有 Cortex-M 或 WCH 风格的 SysTick，或者需要改用独立低功耗定时器（如 LPTIM、RTC 1 kHz 计数器）时，按以下步骤编写自定义端口：

1. 新建端口目录（例如 ``port_custom/`` ），在其中创建 ``mote_port.h`` 和自定义端口源文件（例如 ``port_custom.c`` ）。
2. 在构建系统中排除 ``moteos/port/mote_port.c`` ，改为编译 ``port_custom.c`` ，并将 ``port_custom/`` 加入头文件搜索路径。
3. 以 ``moteos/port/mote_port_template.c`` 为起点实现四个核心操作和可选断言钩子：

.. literalinclude:: ../../moteos/port/mote_port_template.c
   :language: c
   :linenos:

实现上述接口时，必须满足以下契约：

- :c:func:`mote_lock` 与 :c:func:`mote_unlock` 。进入临界区时 :c:func:`mote_lock` 屏蔽所有会调用内核 API 的中断源，并返回进入前的屏蔽状态字，返回 ``0`` 表示进入前中断处于开启状态。 :c:func:`mote_unlock` 按保存的状态字精确恢复屏蔽位。两者必须包含编译器内存屏障（如 GCC ``"memory"`` clobber）。Cortex-M 端口读写 ``PRIMASK`` ；WCH 端口保存并操作 ``mstatus`` 的 ``0x88`` 位组（MIE 与 MPIE）。NMI、HardFault 等无法被该锁屏蔽的异常不得调用任何内核函数。
- :c:func:`mote_sync` 。内核总是在持锁状态下调用该函数，将可观测到的硬件计数进度折算到 ``m->now`` 。固定拍实现读取并清除一次回绕标志即可将 ``m->now`` 加 1，未满 1 ms 的余数留在硬件计数器内。tickless 实现必须执行读回绕标志、读计数值、再读回绕标志的三步采样，若第二次发现跨界则丢弃旧位置重读，先加上 ``m->clock.fraction`` 后再用 32 位整除和取余换算毫秒，禁止引入 64 位软除法。计数器未前进的陈旧中断必须产生零增量。
- :c:func:`mote_wait` 。内核在持锁状态下调用该函数，且返回时必须仍然持锁。进入前内核已确保事件队列为空、没有待上报的丢弃计数，且最近定时槽尚未到期。Cortex-M 在 ``PRIMASK=1`` 下执行 ``dsb`` 、 ``wfi`` 、 ``isb`` （挂起中断可唤醒 ``wfi`` 而不立即抢占）。CH32V003 开启 pending 转事件后持锁执行单次 ``_WFE_`` （若 SDK 未提供 ``_WFE_`` ，则执行 ``__WFI()`` 后立即重新关中断）。等待期间必须保持时基计数器和外部唤醒源处于活动状态。
- :c:func:`mote_assert_fail` 。仅在开启 ``MOTE_ASSERT=1`` 时需要定义。内置 ``mote_port.c`` 提供弱符号死循环，主机端口调用 ``abort()`` 。自定义端口可将其实现为故障停机、记录现场或触发硬件复位。

上板验收检查清单
----------------

硬件首次调通后，按以下顺序完成验收并留存记录：

1. **记录基准信息** 。保存开发板型号、芯片修订版、实测主频、工具链版本与 ABI、 ``SysTick_Handler`` 向量地址、串口波特率、全部编译宏和代码提交号。
2. **验证基础时基** 。用示波器或逻辑分析仪测量定时翻转引脚的周期，核对系统时钟与 :c:macro:`MOTE_HZ` 不存在分频误差。
3. **测量最坏关中断时长** 。分别在 ``MOTE_QUEUE`` 为 ``1`` 、 ``16`` 、 ``255`` 三种配置下，使用 GPIO 翻转和逻辑分析仪捕获临界区长度，覆盖满队未命中的 :c:func:`mote_replace` 、16 槽全满扫描以及最大 ``255`` 字节邮箱收发（ :c:func:`mote_send` 与 :c:func:`mote_receive` ）。
4. **验证唤醒漂移与服务窗口** 。在重复外部早醒场景下测量累计时间漂移，确认最短重装余拍大于最慢 ISR 链路与临界区之和。具体误差边界计算见 :doc:`/explanation/time_and_tickless` 。
5. **实测栈高水位** 。在启动阶段用固定魔数（如 ``0xA5A5A5A5`` ）填充栈区，运行压测负载后检查残留魔数边界，核对实际峰值与 ``.su`` 静态估算结果（分析方法见 :doc:`/guides/testing_and_budget` ）。
