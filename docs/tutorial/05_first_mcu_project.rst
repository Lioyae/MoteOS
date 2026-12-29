第 5 课：将事件内核部署到单片机工程（STM32 与 CH32V003）
====================================================================================================================

前面四课在主机上用 :c:func:`mote_advance` 推进时钟、用 :c:func:`mote_poll` 单步驱动。本课你将对照仓库中的三份真实片上工程代码，依次完成最小点灯移植（STM32F030）以及带串口中断回显的双周期工程（STM32F103 与 CH32V003）。

步骤 1 确定片上工程的编译输入
--------------------------------------------------------------

与主机程序不同，单片机工程不编译 ``moteos/port/host/host.c``，而是接入统一的片上端口实现 ``moteos/port/mote_port.c``。向你的 IDE、Makefile 或 CMake 工程添加以下编译输入：

- **内核与端口源文件。** 加入 ``moteos/src/mote.c`` 和 ``moteos/port/mote_port.c`` 共 2 个文件。
- **头文件搜索目录。** 加入 ``moteos/include``、``moteos/port`` 以及对应架构的端口目录 ``moteos/port/<target>`` 共 3 个目录。
- **全工程一致的宏定义。** 必须定义 :c:macro:`MOTE_HZ` 且与芯片实际 ``SystemCoreClock`` 相等，例如 8 MHz 写 ``-DMOTE_HZ=8000000u``，72 MHz 写 ``-DMOTE_HZ=72000000u``，48 MHz 写 ``-DMOTE_HZ=48000000u``。修改 :c:macro:`MOTE_QUEUE`、:c:macro:`MOTE_SLOTS`、:c:macro:`MOTE_MAIL` 或 :c:macro:`MOTE_TICKLESS` 后，必须对应用和内核执行全量重编。

三种目标芯片对应的端口目录与核心参数如下表所示：

.. list-table::
   :header-rows: 1
   :widths: 18 22 25 35

   * - 目标芯片
     - 端口目录
     - 中断向量配置
     - 厂商支撑文件
   * - STM32F030x6
     - ``moteos/port/cm0plus``
     - 默认强符号 ``SysTick_Handler``
     - CMSIS Core 与 STM32F0 器件头文件、启动文件
   * - STM32F103xB
     - ``moteos/port/cm3``
     - 默认强符号 ``SysTick_Handler``
     - CMSIS Core、STM32F1 器件头文件与 ``system_stm32f1xx.c``
   * - CH32V003
     - ``moteos/port/ch32v``
     - 默认 :c:macro:`MOTE_VECTOR` 为 ``__attribute__((interrupt("machine")))``
     - WCH Core、Peripheral、用户头与 ``system_ch32v00x.c``

``moteos/port/mote_port.c`` 默认在 :c:macro:`MOTE_VECTOR_ENABLE` 为 1 时提供强符号 ``SysTick_Handler``，直接覆盖启动文件中的弱别名。如果你的工程已经定义了自己的 ``SysTick_Handler``，将 :c:macro:`MOTE_VECTOR_ENABLE` 设为 0，并在你的入口里调用一次 :c:func:`mote_systick_irq`。WCH 工具链若使用厂商 ``WCH-Interrupt-fast`` 启动文件，需覆盖 :c:macro:`MOTE_VECTOR` 使其与启动文件 ABI 一致；使用其他 CH32V 型号头文件时可覆盖 :c:macro:`MOTE_CH32_HEADER`。

步骤 2 对照最小片上点灯程序 STM32F030
----------------------------------------------------------------------------

打开 ``examples/stm32f030/main.c``，它把第 1 课的主机点灯程序直接搬到了 STM32F030x6 的 PA5 引脚上：

.. literalinclude:: ../../examples/stm32f030/main.c
   :language: c
   :linenos:

与第 1 课的 ``examples/host/main.c`` 对比，只有四处变化。

1. **切换片上端口头文件（第 5 行）。** 包含 ``mote_systick.h`` 代替主机 ``mote_port.h``，声明 :c:func:`mote_bind`、:c:func:`mote_unbind` 和 :c:func:`mote_systick_irq`。
2. **核对系统时钟与配置宏（第 22 行与第 26 行）。** 复位后先调用 ``SystemCoreClockUpdate()``，再检查 ``SystemCoreClock == MOTE_HZ``，防止时钟树配置和 :c:macro:`MOTE_HZ` 不一致导致毫秒节拍偏快或偏慢。
3. **接管硬件定时器（第 29 行）。** 调用 :c:func:`mote_bind` （``mote_bind(&os)``），在关中断状态下停止旧计时器、清挂起标志并装入第一个 1 ms 计数周期。一个物理 SysTick 只能绑定一个实例，重复绑定会返回 :c:enumerator:`MOTE_BUSY`。
4. **进入事件主循环（第 30 行）。** 调用 :c:func:`mote_loop` 反复执行 :c:func:`mote_poll`，空轮时自动调用 :c:func:`mote_sleep` 进入 ``WFI`` 等待中断唤醒，不再需要手动推进时间。

烧录运行后，连接在 PA5 上的 LED 会每 500 ms 翻转一次。

步骤 3 在 STM32F103 上组合双周期 LED 与串口中断邮箱
----------------------------------------------------------------------------------------------------

接着看 ``examples/stm32f103/main.c``。它在两个周期 LED 槽（PC13 每 500 ms 翻转，PC14 每 1000 ms 翻转）之外，增加了 USART1 接收中断和 1 字节宽的事务邮箱 ``uart_mb``：

.. literalinclude:: ../../examples/stm32f103/main.c
   :language: c
   :linenos:

按启动和运行顺序检查这段工程代码的关键实践。

1. **定义单字节事务邮箱（第 8 至 10 行、第 35 至 39 行）。** ``uart_mb`` 深度为 :c:macro:`MOTE_QUEUE`，格宽为 1 字节，绑定在事件 ID ``EVT_UART`` （下标 1）上。普通周期事件 ``EVT_LED`` 和 ``EVT_HEART`` 仍使用 :c:macro:`MOTE_ENTRY`。
2. **保持严格的启动顺序（第 60 至 74 行）。** 先执行 ``SystemInit()`` 和 ``SystemCoreClockUpdate()``，校验 ``SystemCoreClock == MOTE_HZ``，再依次调用 :c:func:`mote_init`、登记两个 :c:func:`mote_every` 槽、调用 :c:func:`mote_bind`。全部成功后才调用 ``gpio_init()`` 打开外设并使能 ``USART1_IRQn``，最后进入 :c:func:`mote_loop`。这样可以保证业务中断在内核完成初始化与时钟绑定前不会触发。
3. **中断内只做最短路径收字节并投递（第 76 至 82 行）。** ``USART1_IRQHandler`` 读取 ``USART1->DR`` 后直接调用 :c:func:`mote_send` 将局部字节 ``c`` 拷贝进邮箱并退出中断，不在中断中阻塞等待串口发送。
4. **前台处理器取出字节并回显（第 18 至 27 行）。** ``uart_handler`` 在前台调用 :c:func:`mote_receive` 读取单字节，等待 ``USART_SR_TXE`` 后写回 ``USART1->DR``。

使用 115200 8N1 串口终端连接 PA9（TX）和 PA10（RX），发送任意字符会收到原样回显，同时 PC13 和 PC14 分别以 500 ms 和 1000 ms 周期翻转。

步骤 4 迁移到 RISC-V 单片机 CH32V003
----------------------------------------------------------------------

对比 ``examples/ch32v003/main.c``，事件表、邮箱定义和核心调度逻辑与 STM32F103 完全一致：

.. literalinclude:: ../../examples/ch32v003/main.c
   :language: c
   :linenos:

从 Cortex-M 切换到 CH32V003 时，只多出三处板级与工具链差异。

1. **显式使能 SysTick 中断线（第 69 行）。** Cortex-M 内核在配置 SysTick 控制寄存器后会自动产生系统异常，而 CH32V003 的 PFIC 需要额外调用 ``NVIC_EnableIRQ(SysTick_IRQn)``，否则 SysTick 中断不会响应。务必在 ``mote_bind(&os)`` 之后、进入 ``mote_loop(&os)`` 之前调用这一行。
2. **中断函数属性（第 75 行）。** ``USART1_IRQHandler`` 带有 ``__attribute__((interrupt("machine")))``，与端口默认的 :c:macro:`MOTE_VECTOR` 保持相同的 RISC-V 机器态中断保存约定。
3. **外设寄存器命名（第 15 行、第 23 至 25 行、第 43 至 57 行）。** CH32V003 使用 ``OUTDR``、``STATR``、``DATAR`` 和 ``PD5``、``PD6`` 对应 USART1，PC0 和 PC1 对应两路 LED，其余 MoteOS API 调用一行未改。

烧录后通过 PD5（TX）与 PD6（RX）接入 115200 8N1 串口终端，输入字符即刻回显，PC0 每 500 ms 翻转，PC1 每 1000 ms 翻转。

下一步
------

你已经完成了 MoteOS v2 从主机到单片机的完整入门流程。根据你的下一步工程目标，可以继续阅读对应指南：

- 要将 MoteOS 移植到其他单片机或自建定时器后端，请阅读 :doc:`/guides/porting`。
- 要在电池供电场景下开启 :c:macro:`MOTE_TICKLESS` 长拍休眠并评估时钟误差边界，请阅读 :doc:`/guides/lowpower_tickless`。
- 要查阅所有 API 精确签名、返回码和配置宏，请阅读 :doc:`/reference/api` 与 :doc:`/reference/config_and_footprint`。
