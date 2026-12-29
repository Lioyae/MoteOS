编译配置宏与静态资源预算参考
==============================

本页列出 MoteOS v2 的全部编译配置宏、端口宏、ABI 一致性要求、32 位静态 RAM 构成以及实测 Flash、栈与链接 ELF 数据。
复现测试与测量命令参阅 :doc:`/guides/testing_and_budget`。

内核配置宏
----------

以下宏在 ``moteos/include/mote_config.h`` 中提供默认值并在编译期执行范围检查。
覆盖默认值时通过编译器 ``-D`` 选项传入全工程统一的定义。

.. c:macro:: MOTE_QUEUE

   FIFO 事件队列容量（条目数）。

   - 默认值为 ``16``。
   - 合法范围为 ``1..255``。超出范围触发编译错误 ``MOTE_QUEUE: 1..255, MOTE_SLOTS: 1..16``。
   - 取 2 的幂时索引回绕使用位掩码 ``pos & (MOTE_QUEUE - 1)``；非 2 的幂时使用比较减法回绕。
   - 直接改变 ``struct mote`` 的大小与 ABI 布局。

.. c:macro:: MOTE_SLOTS

   共享定时槽数量（单次与周期计划共用）。

   - 默认值为 ``8``。
   - 合法范围为 ``1..16``。超出范围触发编译错误 ``MOTE_QUEUE: 1..255, MOTE_SLOTS: 1..16``。
   - 每轮到期扫描使用单字位图跟踪已访问槽，单轮扫描上界为 ``MOTE_SLOTS * MOTE_SLOTS``。
   - 直接改变 ``struct mote`` 的大小与 ABI 布局。

.. c:macro:: MOTE_MAIL

   事务邮箱功能编译期开关。

   - 默认值为 ``1`` ，表示启用事务邮箱。
   - 合法值为 ``0`` 或 ``1``。其他值触发编译错误 ``Feature flags must be 0 or 1``。
   - 设为 ``0`` 时移除 :c:struct:`mote_box_t`、:c:func:`mote_send`、:c:func:`mote_receive`、:c:struct:`mote_entry_t` 中的 ``box`` 字段以及 ``struct mote`` 中的 ``receiving`` 和 ``fault`` 字段，同时将 :c:macro:`MOTE_ENTRY` 展开为两成员初始化列表。
   - 同时改变 ``struct mote`` 与 :c:struct:`mote_entry_t` 的大小与 ABI 布局。

.. c:macro:: MOTE_ASSERT

   内部不变量断言开关。

   - 默认值为 ``0`` ，表示关闭断言。
   - 合法值为 ``0`` 或 ``1``。其他值触发编译错误 ``Feature flags must be 0 or 1``。
   - 设为 ``1`` 时启用 ``moteos/port/mote_hal.h`` 中的 ``CHECK(x)`` 宏并声明 :c:func:`mote_assert_fail`。
   - 不改变结构体布局，但 ``mote.c`` 与端口源文件必须使用一致取值以保证 :c:func:`mote_assert_fail` 符号匹配。

.. c:macro:: MOTE_TICKLESS

   片上端口变长低功耗节拍开关。

   - 默认值为 ``0`` ，表示固定 1 ms 节拍。
   - 合法值为 ``0`` 或 ``1``。其他值触发编译错误 ``Feature flags must be 0 or 1``。
   - 设为 ``0`` 时，SysTick 始终按 1 ms 固定段运行，未满毫秒余数留在硬件计数器内。
   - 设为 ``1`` 时，:c:func:`mote_wait` 在空闲睡眠前停表结算并按安全上限装载长段，在 RAM 中保留 ``clock.position`` 与 ``clock.fraction``。原理详见 :doc:`/explanation/time_and_tickless`。
   - 不改变 ``struct mote`` 布局（``clock`` 子结构始终保留 3 个 ``uint32_t`` 字段），仅影响端口编译结果。

.. list-table:: 内核配置宏速查表
   :header-rows: 1
   :widths: 20 12 16 14 38

   * - 宏名
     - 默认值
     - 合法范围
     - 改变 ABI
     - 作用
   * - :c:macro:`MOTE_QUEUE`
     - ``16``
     - ``1..255``
     - 是
     - 环形 FIFO 事件队列容量
   * - :c:macro:`MOTE_SLOTS`
     - ``8``
     - ``1..16``
     - 是
     - 共享定时槽数量
   * - :c:macro:`MOTE_MAIL`
     - ``1``
     - ``0`` 或 ``1``
     - 是
     - 启用或裁掉变长事务邮箱
   * - :c:macro:`MOTE_ASSERT`
     - ``0``
     - ``0`` 或 ``1``
     - 否
     - 启用内部不变量断言与 :c:func:`mote_assert_fail`
   * - :c:macro:`MOTE_TICKLESS`
     - ``0``
     - ``0`` 或 ``1``
     - 否
     - 固定 1 ms 拍与 Tickless 长拍切换

端口与平台配置宏
----------------

以下宏由 ``moteos/port/mote_port.c``、``moteos/port/cortex.h`` 与 ``moteos/port/ch32v/mote_port.h`` 使用或定义。

.. c:macro:: MOTE_HZ

   片上 SysTick 计数器的实际输入频率（单位 Hz）。

   - 无默认值。编译 ``moteos/port/mote_port.c`` 时必须显式定义，未定义触发编译错误 ``Define MOTE_HZ to the counter frequency``。
   - 必须满足 ``MOTE_HZ <= 0xffffffffu``、``MOTE_HZ % 1000u == 0``，且每毫秒周期数 ``CYCLES = MOTE_HZ / 1000u`` 满足 ``2 <= CYCLES <= MOTE_MAX_CYCLES``。否则触发编译错误 ``Invalid counter frequency``。
   - 运行期间硬件计数频率须与宏值保持一致；变频前须先解绑并重新验证配置。

.. c:macro:: MOTE_MIN_CYCLES

   Tickless 模式下允许装载的最短长睡周期数。

   - 默认值为 ``2u``。
   - 合法范围为 ``2 .. CYCLES`` （其中 ``CYCLES = MOTE_HZ / 1000u``）。超出范围触发编译错误 ``Invalid minimum service interval``。
   - 启用 :c:macro:`MOTE_TICKLESS` 时，若本次睡眠所需周期数 ``ms * CYCLES - clock.fraction`` 小于 :c:macro:`MOTE_MIN_CYCLES`，端口放弃长睡并恢复 1 ms 固定段。实板应按测得的最坏中断延迟与停表重装耗时上调该值。

.. c:macro:: MOTE_VECTOR_ENABLE

   控制是否由 ``moteos/port/mote_port.c`` 定义强符号 ``SysTick_Handler``。

   - 默认值为 ``1``。
   - 合法值为 ``0`` 或 ``1``。其他值触发编译错误 ``MOTE_VECTOR_ENABLE must be 0 or 1``。
   - 当工程已有自有 ``SysTick_Handler`` 强入口时设为 ``0``，并在该入口内调用 :c:func:`mote_systick_irq` 一次。

.. c:macro:: MOTE_VECTOR

   附加在内置 ``SysTick_Handler`` 定义上的编译器中断属性宏。

   - Cortex-M 端口（``moteos/port/cortex.h``）默认定义为空；CH32V 端口（``moteos/port/ch32v/mote_port.h``）默认定义为 ``__attribute__((interrupt("machine")))``。
   - 仅在 :c:macro:`MOTE_VECTOR_ENABLE` 为 ``1`` 时生效。使用厂商自定义中断属性（例如 WCH fast 中断 ABI）且启动向量表与之对应时，可通过 ``-D`` 覆盖。

.. c:macro:: MOTE_MAX_CYCLES

   具体目标硬件计数器单段可装载的最大周期数，由端口头文件定义，供 ``mote_port.c`` 做频率与长睡限幅检查。

   - Cortex-M0+ 与 Cortex-M3（``moteos/port/cortex.h``）定义为 ``16777216u`` ，对应 24 位 ``SYSTICK_LOAD`` 上限 ``0xFFFFFF + 1``。
   - CH32V（``moteos/port/ch32v/mote_port.h``）定义为 ``UINT32_MAX`` ，对应 32 位 ``CNT`` 与 ``CMP`` 上限 ``4294967295u``。

   Tickless 单次最大可装载整毫秒数按以下整数公式计算：

   .. code-block:: c

      CYCLES     = MOTE_HZ / 1000u
      SAFE_LIMIT = (UINT32_MAX - CYCLES) / 2u
      LIMIT      = min(MOTE_MAX_CYCLES, SAFE_LIMIT)
      CAP        = LIMIT / CYCLES

   例如 48 MHz Cortex-M 目标的 ``CYCLES = 48000``、``LIMIT = 16777216``，``CAP = 349`` 毫秒；350 毫秒睡眠将自动分为两段。

.. c:macro:: MOTE_CH32_HEADER

   CH32V 端口包含的厂商器件头文件名。

   - 默认值为 ``<ch32v00x.h>``。
   - 移植到其他 WCH CH32V 系列芯片时通过 ``-D`` 指定对应器件头，同时须核对 ``SysTick`` 寄存器位宽、计数方向、比较重载语义与等待指令序列。

ABI 一致性与编译要求
--------------------

1. **全工程配置统一**。所有包含 ``mote.h`` 或 ``mote_storage.h`` 的翻译单元必须使用完全相同的 ``-D`` 配置宏。修改 :c:macro:`MOTE_QUEUE`、:c:macro:`MOTE_SLOTS` 或 :c:macro:`MOTE_MAIL` 会改变 ``struct mote`` 或 :c:struct:`mote_entry_t` 的成员偏移与总大小，改动后必须执行全量清洁重编，不得混用旧对象文件。
2. **断言配置一致**。修改 :c:macro:`MOTE_ASSERT` 后须同时重编 ``mote.c`` 与端口实现文件，确保 ``CHECK`` 调用点与 :c:func:`mote_assert_fail` 定义保持一致。
3. **编译方言与告警**。内核公共头、``moteos/src/mote.c``、内置端口与示例均按严格 C99 编译，推荐编译选项为 ``-std=c99 -Wall -Wextra -Werror -pedantic -Wvla -Os -ffreestanding``，厂商头文件目录通过 ``-isystem`` 引入；独立编译的厂商 SDK 源文件按其要求使用 ``-std=gnu99``。

静态 RAM 占用明细（32 位目标）
------------------------------

以下字节数对应 32 位目标 ABI（指针 4 B、``uint32_t`` 4 B、``uint16_t`` 2 B、``uint8_t`` 与 ``bool`` 1 B），与 ``moteos/include/mote_storage.h`` 布局及 ``docs/test.md`` 实测值一致。

.. list-table:: 32 位目标静态内存构成
   :header-rows: 1
   :widths: 30 28 42

   * - 对象或结构
     - 字节公式
     - 默认或典型数值
   * - ``mote_event_t`` （单条队列项）
     - ``8 B`` （4 B 指针 + 2 B ID + 2 B 对齐）
     - 默认 16 项共 ``128 B``；最大 255 项共 ``2040 B``
   * - ``mote_slot_t`` （单个定时槽）
     - ``16 B`` （``due``、``period``、``arg`` 各 4 B，``id`` 2 B，``policy`` 与 ``active`` 各 1 B）
     - 默认 8 槽共 ``128 B``；最大 16 槽共 ``256 B``
   * - ``mote_t`` 实例元数据与对齐
     - 启用邮箱 ``52 B``；关闭邮箱 ``44 B``
     - 含表指针、钩子、时钟、计数、驱动标志与 12 B 的 ``clock`` 子结构
   * - ``mote_t`` 实例总计（启用邮箱）
     - ``52 + 8 * MOTE_QUEUE + 16 * MOTE_SLOTS``
     - 默认配置（16 队列、8 槽）占 ``308 B``；最大配置（255 队列、16 槽）占 ``2348 B``
   * - 片上端口静态路由指针 ``owner``
     - ``4 B`` （位于 ``mote_port.o`` 的 ``.bss``）
     - 默认实例加片上端口合计 ``312 B``
   * - :c:struct:`mote_entry_t` （只读事件表项）
     - 启用邮箱 ``12 B``；关闭邮箱 ``8 B``
     - 视板级链接脚本通常放于 Flash 只读段，不占 RAM
   * - :c:struct:`mote_box_t` 与附属缓冲区
     - ``24 + depth + depth * width``
     - 24 B 描述符、``depth`` 字节长度表与 ``depth * width`` 数据区

上述计算不含应用借用参数对象、外设驱动缓冲、运行栈与中断现场。
最大配置（``MOTE_QUEUE=255``、``MOTE_SLOTS=16``、``MOTE_ASSERT=1``）仅用于容量压测，其实例 RAM 已超出 2 KB RAM 单片机范围。

Flash、端口与单函数栈实测数据
-----------------------------

以下数据摘自仓库验证记录 ``docs/test.md``，所有体积与栈帧数字单位均为字节。
交叉编译统一使用 ``-std=c99 -Os -ffreestanding -fstack-usage`` 并关闭 LTO，告警与主机严格 C99 构建相同。
ARM 目标使用 Thumb 指令集，RV32 目标使用压缩指令集并启用 ``zicsr``、``zifencei`` 扩展。

测量工具链版本如下：

.. code-block:: text

   arm-none-eabi-gcc (GNU Tools for STM32 14.3.rel1.20251027-0700) 14.3.1 20250623
   riscv32-pico-elf-gcc (ga690b2cf8) 16.1.0

.. list-table:: 默认配置（16 队列、8 槽、启用邮箱）目标文件体积与单函数最大栈帧（字节）
   :header-rows: 1
   :widths: 12 16 10 12 14 18 18

   * - 目标
     - 内核代码与只读数据
     - 距 2560 余量
     - 固定拍端口
     - Tickless 端口
     - 核心最大单帧（``.su``）
     - 固定端口最大单帧（``.su``）
   * - ``ch32v``
     - ``2454``
     - ``106``
     - ``384``
     - ``594``
     - ``64`` (``schedule``)
     - ``64`` (``SysTick_Handler``)
   * - ``cm0plus``
     - ``1988``
     - ``572``
     - ``264``
     - ``472``
     - ``48`` (``schedule``)
     - ``16`` (``mote_unbind``)
   * - ``cm3``
     - ``1894``
     - ``666``
     - ``216``
     - ``380``
     - ``56`` (``mote_poll``)
     - ``8`` (``mote_unbind``)
   * - ``sdk-ec``
     - ``2546``
     - ``14``
     - ``436``
     - ``704``
     - ``36`` (``schedule``)
     - ``40`` (``SysTick_Handler``)
   * - ``sdk-imc``
     - ``2454``
     - ``106``
     - ``460``
     - ``664``
     - ``64`` (``schedule``)
     - ``64`` (``SysTick_Handler``)

目标口径与约束说明如下：

- ``cm0plus`` 与 ``cm3`` 分别对应 Cortex-M0+ 与 Cortex-M3。``ch32v`` 行使用最小桩头文件，仅用于校验交叉编译与寄存器偏移；评估 WCH CH32V 真实成本应以 ``sdk-ec`` 与 ``sdk-imc`` 行为准。
- ``sdk-imc`` 使用 WCH 官方 SDK 头和 RV32IMC 与 ``ilp32``；``sdk-ec`` 使用相同 SDK 头和 RV32EC 与 ``ilp32e`` （CH32V003 采用 16 寄存器 E 扩展）。
- 固定拍端口独立目标门槛为小于 ``512 B``。开启 :c:macro:`MOTE_TICKLESS` 时，``sdk-imc`` 与 ``sdk-ec`` 端口分别超出 ``512 B`` 门槛 ``152 B`` 与 ``192 B``。
- 表中栈数值为 ``.su`` 报告的单函数静态栈帧上界，不是全调用链总栈深。规划系统栈时须按实际调用链累加。前台链依次经过 ``mote_loop``、``mote_poll``、``timers`` 与 ``enqueue``，等待链依次经过 ``mote_wait``、``arm_sleep`` 与 ``mote_sync``，中断链依次经过 ``SysTick_Handler``、``mote_systick_irq`` 与 ``mote_sync``。累加结果还须叠加中断硬件压栈现场、SDK WFE 序列、运行库辅助函数、应用事件处理器与丢弃钩子以及更高优先级嵌套 ISR。
- 周期相位取余在 Cortex-M0+ 上可能调用 ``__aeabi_uidivmod``，在 RV32E 目标上会调用 ``__mulsi3``、``__umodsi3`` 与 ``__udivsi3``。``nm`` 与 ``objdump`` 检查确认不存在任何堆分配符号，也不存在 64 位软除法或取余辅助函数。最终应用栈高水位仍须在实板上以填充法实测确认。

链接 ELF 实测样本
-----------------

下表记录同一工具链下各链接样例的段汇总结果（单位均为字节）。
``代码`` 列合并 ``.text``、向量表与 WFE ``.highcode``；``Flash`` 列计入代码、常量与有初值数据的装载成本；``RAM`` 列计入 ``.data`` 与 ``.bss`` （含小数据段）。

.. list-table:: 链接 ELF 体积汇总（字节）
   :header-rows: 1
   :widths: 32 10 10 10 12 13 13

   * - ELF 样本
     - 代码
     - 常量
     - 初值
     - 零初始化
     - Flash
     - RAM
   * - ``cm0plus-fixed.elf``
     - ``2612``
     - ``12``
     - ``0``
     - ``312``
     - ``2624``
     - ``312``
   * - ``cm3-fixed.elf``
     - ``2190``
     - ``12``
     - ``0``
     - ``312``
     - ``2202``
     - ``312``
   * - ``stm32f103.elf``
     - ``2618``
     - ``36``
     - ``28``
     - ``376``
     - ``2682``
     - ``404``
   * - ``ch32v-fixed.elf``
     - ``2556``
     - ``12``
     - ``0``
     - ``312``
     - ``2568``
     - ``312``
   * - ``stm32f030.elf``
     - ``2772``
     - ``28``
     - ``4``
     - ``312``
     - ``2804``
     - ``316``
   * - ``sdk-imc-ch32v003.elf``
     - ``3454``
     - ``36``
     - ``28``
     - ``376``
     - ``3518``
     - ``404``
   * - ``sdk-imc-ch32v003_lowpower.elf``
     - ``3660``
     - ``208``
     - ``4``
     - ``316``
     - ``3872``
     - ``320``
   * - ``sdk-ec-ch32v003.elf``
     - ``3630``
     - ``36``
     - ``28``
     - ``376``
     - ``3694``
     - ``404``
   * - ``sdk-ec-ch32v003_lowpower.elf``
     - ``3878``
     - ``208``
     - ``4``
     - ``316``
     - ``4090``
     - ``320``
   * - ``qemu-fixed.elf``
     - ``2468``
     - ``0``
     - ``0``
     - ``316``
     - ``2468``
     - ``316``
   * - ``qemu-tickless.elf``
     - ``2628``
     - ``0``
     - ``0``
     - ``316``
     - ``2628``
     - ``316``

链接样本与工具链说明如下：

- 固定拍 ``*-fixed.elf`` 样本以 ``main`` 为入口，保留完整内核、端口与一个事件表，并链接 32 位算术辅助库。RISC-V 链接器松弛优化会缩短部分跳转指令。
- 板级示例 ELF 使用真实厂商 SDK 解析外设符号、保留 IRQ 并启用段回收，用于核查依赖与体积；实际烧录须配合厂商启动文件、向量表、链接脚本与存储布局。
- ``qemu-fixed.elf`` 与 ``qemu-tickless.elf`` 包含在 ``stm32vldiscovery`` （Cortex-M3）上运行的完整仿真向量表与启动初始化代码。
- 本机测试所用的 ``riscv32-pico-elf-gcc`` 默认 ``libgcc`` 面向 RV32I，在 RV32EC 与 ``ilp32e`` 链接时会报 I/E ISA 冲突，因此 ``sdk-ec-*`` 检查样本改链接仓库内 ``tests/rv32e/arithmetic.c`` 提供的 3 个 32 位辅助函数（主机已对照 10000 组输入验证，覆盖零除数与最高位）。量产上板应使用配套 ``ilp32e`` 运行库并按目标工具链重新测量。
- 仓库验证记录中的 SDK 例程、启动文件与板厂中断 ABI 尚未在真实物理芯片上实测；重新测量时须同步核对编译器和 SDK 版本。
