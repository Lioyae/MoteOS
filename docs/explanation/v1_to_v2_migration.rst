从 v1 演进到 v2 的设计决策与迁移对照
============================================

MoteOS v2 不是在 v1 基础上的增量补丁，而是一次针对架构边界、时序语义和资源预算的重新设计。
v1 在代码审计和边界测试中暴露出八类结构性缺陷，它们集中在调度公平性、全局状态耦合、回绕边界、邮箱安全和 SysTick 并发记账上。
本文解释每一项审计发现如何催生了 v2 的具体架构，提供完整的 v1 到 v2 迁移映射，并列明 v2 主动接受的设计取舍与需要实板复核的场景。

v1 审计发现的八类结构性缺陷
------------------------------

下表总结了从 v1 代码审查中定位的八类问题，以及 v2 对应的结构性解法。

.. list-table:: v1 缺陷审计与 v2 设计响应
   :header-rows: 1
   :widths: 22 39 39

   * - 审计定位与主题
     - v1 的缺陷与可构造失败
     - v2 的结构性响应
   * - 1. 同步任务与延时槽割裂
     - ``mote_poll`` 先运行完 ``mote_process_tasks`` 中所有到期的同步任务，再另扫一遍延迟槽。FIFO 中早已排队的事件会被多个同步任务连续插队阻塞。
     - 取消独立同步任务模型，统一为单一共享定时表。所有到期项只向 FIFO 投递，每轮 :c:func:`mote_poll` 至多执行一个业务处理器，调度延迟可预期。
   * - 2. 公共头与端口及测试耦合
     - 公共头 ``mote.h`` 直接依赖端口，暴露裸入队、内部记账与测试注入宏 ``TEST_INJECT``，导致测试构建与生产构建执行不同的内核代码路径。
     - 拆分 ``mote.h``、``mote_config.h``、``mote_storage.h`` 与 ``mote_hal.h``。生产代码移除所有测试条件分支，Host 端口在 :c:func:`mote_unlock` 边界注入模拟抢占。
   * - 3. 全局状态分散与复位残留
     - 任务槽、邮箱、丢弃钩子和时钟余数分散在多处静态全局变量中。清空队列重新初始化后，旧钩子或旧时基余数仍可能继续生效。
     - 全部调度与计时状态收归 :c:type:`mote_t` 实例，要求静止初始化。:c:func:`mote_init` 先全表校验再统一清零实例及全部已绑定邮箱。
   * - 4. 哨兵 ``0xFFFFFFFF`` 与回绕冲突
     - ``MOTE_TICK_NONE`` 定义为 ``0xFFFFFFFF``，既是合法绝对到期点又是空标志。``mote_next_due_locked`` 对久拖过去项与远期项求绝对差时可能超过半圈。
     - :c:func:`mote_next` 改用带 ``valid`` 位的 :c:type:`mote_due_t`，内核统一按相对 ``now`` 的无符号距离判定，``0xFFFFFFFF`` 成为完全合法的截止时刻。
   * - 5. 替换语义模糊与邮箱越界风险
     - ``mote_event_post_replace`` 实际只覆盖队尾首个匹配项，注释却暗示全局唯一。邮件通知可被同 ID 普通替换覆盖，接收 API 缺少目标缓冲区容量参数。
     - 公开队尾向前首个匹配项替换规则。邮箱强制独占事件 ID，:c:func:`mote_receive` 增加 ``capacity`` 与 :c:enumerator:`MOTE_TOO_SMALL`，漏取锁存 :c:enumerator:`MOTE_CORRUPT`。
   * - 6. 临界区内执行丢弃钩子
     - 满队路径 ``mote_note_dropped`` 在关中断区间内直接调用用户钩子。即便加了递归防重入，任意用户代码仍会大幅拉长中断屏蔽时间。
     - 锁内只做 32 位计数并置位 ``pending``，前台在 :c:func:`mote_poll` 出队之前解锁批量回调一次。
   * - 7. SysTick 记账多方争用
     - ``mote_systick_account`` 与 ``mote_idle`` 对重装零窗口、早醒和迟到中断缺乏统一模型，读标志与读计数之间及多次绕回存在未闭合竞态。
     - 建立单一结算入口 :c:func:`mote_sync`，以双读跨界采样、余数累加、安全分段上限 ``CAP`` 和明确误差界封闭所有路径。
   * - 8. 构建门槛与验证口径松散
     - 严格 C99 pedantic 检查尚未全量统一，RV32 旧 Flash 门槛宽松（2816 B），仅靠桩构建无法反映真实 SDK 与硬件等待成本。
     - 统一严格 C99 与 ``-Wvla``，收紧 Cortex-M0+ 与 RV32 内核 Flash 门槛至 2560 B 以内，分层区分独立模型、桩、真实 SDK 与上板实测证据。

这些改动共同遵循同一条约束，内核只保留能够被单一模型严格证明的机制。
同步任务、隐式槽池、全局测试钩子和循环追赶计数器看似提供了便利，实则破坏了临界区时间上界与队列顺序一致性。
把它们删除并用静态实例、显式槽号和单轮单事件模型替代后，内核在 Cortex-M0+ 上缩减到 1988 B，在 Cortex-M3 上缩减到 1894 B，同时能通过 Host 随机交错测试与独立线性参考模型逐条核对。

v1 到 v2 接口与用法迁移对照
----------------------------------

现有 v1 工程迁移到 v2 时，可按以下映射表逐项替换。

.. list-table:: v1 到 v2 迁移映射清单
   :header-rows: 1
   :widths: 28 72

   * - v1 原入口或用法
     - v2 对应做法与原因
   * - 无参 ``mote_init``、``poll``、``loop``、``sleep`` 与全局 Host 状态
     - 静态分配 :c:type:`mote_t` 并显式传入全部 API，片上通过 :c:func:`mote_bind` 绑定硬件时基。:c:func:`mote_poll` 明确区分 :c:enumerator:`MOTE_BUSY` 与 :c:enumerator:`MOTE_EMPTY`，多实例交错运行互不污染。
   * - ``mote_event_post``、``post_replace``、``MOTE_ENTRY``
     - 对应 :c:func:`mote_post`、:c:func:`mote_replace` 与 :c:macro:`MOTE_ENTRY`。入口即校验事件 ID 与处理器非空，未注册 ID 直接返回 :c:enumerator:`MOTE_PARAM`，不再延后到派发阶段才丢弃。
   * - ``post_delayed``、``delayed_replace``、``cancel_delayed``
     - 业务通过编译期枚举显式分配静态槽号，调用 :c:func:`mote_once` 设定或覆盖同槽，调用 :c:func:`mote_cancel` 按槽撤销。需要满队保留重试时传 :c:enumerator:`MOTE_RETRY`，否则传 :c:enumerator:`MOTE_DROP` 或 :c:enumerator:`MOTE_LATEST`。外挂无限软定时器需由应用自行核算并发槽位上限。
   * - ``mote_task_init``、``start``、``stop`` 与 ``MOTE_EVT_TASK``
     - 改为事件表项配合 :c:func:`mote_every`，策略选 :c:enumerator:`MOTE_DROP` 或 :c:enumerator:`MOTE_LATEST`，停止改用 :c:func:`mote_stop`。若业务依赖旧版重复启动的幂等语义，由应用自行维护启动标志。若某任务必须在 FIFO 满队时依然独立运行，应改为应用自定义前台服务并自行保证唤醒。
   * - ``MOTE_MAILBOX_DEF``、``send``、``recv``
     - 静态定义带 ``bytes`` 与 ``entries`` 容量的 :c:type:`mote_box_t` 并绑定到事件表的独占 ID。发信用 :c:func:`mote_send`，收信用带目标容量的 :c:func:`mote_receive`。旧版在回调中 ``while`` 循环排空的写法必须改为每个通知只成功取一封。
   * - ``dropped_count``、``set_drop_hook``
     - 改用 :c:func:`mote_drops` 读取本实例累计丢弃快照，用 :c:func:`mote_hook` 注册前台批量观察器。需要逐次定位丢弃来源时，在投递点直接检查返回值 :c:enumerator:`MOTE_FULL`。
   * - ``MOTE_TICK_NONE``、``next_due``、``tick_set``
     - 改用 :c:func:`mote_next` 读取 :c:type:`mote_due_t`，其中包含 ``valid`` 与 ``ms`` 字段。初始时间由 :c:func:`mote_init` 设定，Host 测试端用 :c:func:`mote_advance` 推进，片上运行期由端口独占，取消运行期强改时刻。
   * - ``SysTick_Handler``、``port_systick_handler``
     - 统一使用 :c:func:`mote_bind` 与 :c:func:`mote_unbind`。端口默认提供强 ``SysTick_Handler``；工程已有自有向量时定义 ``MOTE_VECTOR_ENABLE=0`` 并转发调用一次 :c:func:`mote_systick_irq`，或覆写 :c:macro:`MOTE_VECTOR`。禁止同时转发又手工加拍。
   * - ``TASK_SLOT_MAX``、``DELAYED_MAX``、``CATCHUP_MAX``、``TEST_INJECT``
     - 定时槽预算统一为 :c:macro:`MOTE_SLOTS`。相位取余公式消除 ``CATCHUP_MAX``。移除公共 ``TEST_INJECT`` 宏，将抢占测试迁往 Host HAL，并同步更新全部示例配置。

三个高频迁移模式的写法变化
--------------------------

在实际迁移中，周期任务、邮箱消费与自定义 SysTick 向量最容易因沿用旧习惯而引入隐蔽错误。
下面分别给出新旧模式的概念对比。

周期任务转为事件表与静态槽
~~~~~~~~~~~~~~~~~~~~~~~~~~

v1 把周期任务作为与事件并列的独立实体，拥有专属启动句柄和同步执行路径。
v2 将其降维为普通事件处理器加一个编号固定的周期槽，所有工作统一经由 FIFO 派发。

.. code-block:: c

   /* v2 推荐模式，事件表登记处理器并显式分配常量槽号 */
   enum { EVT_BLINK = 0 };
   enum { SLOT_BLINK = 0 };

   static const mote_entry_t events[] = {
       MOTE_ENTRY(on_blink, NULL),
   };

   /* 静止初始化后，在静态槽 SLOT_BLINK 上登记 500 ms 周期计划 */
   mote_init(&os, events, 1, 0);
   mote_every(&os, SLOT_BLINK, EVT_BLINK, NULL, 500, MOTE_DROP);

如果需要动态修改周期并从当前时刻重新计时，直接调用 :c:func:`mote_restart`。
如果需要撤掉该周期计划，调用 :c:func:`mote_stop`。不要在 ISR 中调用 :c:func:`mote_cancel`，因为 :c:func:`mote_cancel` 遇到活动周期槽会返回 :c:enumerator:`MOTE_BUSY`。

邮箱回调从循环排空改为单通知单取
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

v1 示例习惯在单个回调中用 ``while (recv(...) == OK)`` 一次性把邮箱读空。
在 v2 中，每封邮件对应 FIFO 中的一条独立通知。
内核在派发某条通知时把 ``m->receiving`` 指向该邮箱，首次成功 :c:func:`mote_receive` 后立即将其清零，后续邮件留给队列中排在后面的对应通知。

.. code-block:: c

   /* v2 正确模式，每次通知只成功取一封，缓冲过短则在当次回调内重试 */
   static void on_uart_rx(mote_t *m, uint16_t id, void *arg, void *ctx)
   {
       uint8_t small[8];
       uint8_t full[32];
       uint8_t len = 0;
       mote_status_t st;
       (void)arg;
       (void)ctx;

       st = mote_receive(m, id, small, sizeof small, &len);
       if (st == MOTE_TOO_SMALL) {
           /* 原邮件仍保留，立即换足量缓冲区重取 */
           st = mote_receive(m, id, full, sizeof full, &len);
           if (st == MOTE_OK) {
               handle_frame(full, len);
           }
           return;
       }
       if (st == MOTE_OK) {
           handle_frame(small, len);
       }
   }

如果处理器在某些业务分支打算丢弃这封邮件，依然必须用足够大的缓冲区调用 :c:func:`mote_receive` 将其取走。
直接返回会导致 ``m->receiving`` 保持非空，触发 :c:enumerator:`MOTE_CORRUPT` 并锁存实例故障。

接管已有工程的 ``SysTick_Handler``
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

若既有工程（例如配合厂商 HAL 库或其他板级驱动）已经定义了强 ``SysTick_Handler``，直接编译 ``moteos/port/mote_port.c`` 会引发符号重定义。
正确做法是在全工程编译选项中添加 ``-DMOTE_VECTOR_ENABLE=0`` 关闭端口默认向量，再在工程唯一的中断入口中转发调用一次 :c:func:`mote_systick_irq`。

.. code-block:: c

   /* 在编译期定义 MOTE_VECTOR_ENABLE=0 后，由应用唯一入口转发一次 */
   void SysTick_Handler(void)
   {
       mote_systick_irq();
   }

切勿在同一个工程里既保留默认向量又手动调用 :c:func:`mote_systick_irq`，也不要在调试代码里额外读取 Cortex-M 的 ``SYSTICK_CTRL`` 寄存器（因为读取该寄存器会清掉 ``COUNTFLAG``，导致内核丢失这一毫秒的硬件回绕标志）。

设计取舍与硬件复核边界
----------------------

v2 的每一个精简决定都有明确的适用边界。
下表记录了五项核心架构取舍的当前依据，以及将工程部署到真实硬件时必须通过实测数据复核的场景。

.. list-table:: v2 核心设计取舍与实板复核场景
   :header-rows: 1
   :widths: 20 38 42

   * - 设计决策
     - 当前依据
     - 需要用实板数据复核的场景
   * - 默认 8 个共享定时槽，编译上限 16
     - 覆盖 v1 的 4 个延时槽加 4 个任务槽，保证 ``visited`` 位图安全且单轮扫描严格受限于 ``S^2``，默认表体积控制在 128 B。
     - 当应用在内核之上外挂多个软定时器或共用静态槽池时，需要记录启动峰值与稳态下的并发槽高水位。
   * - 丢弃统计在前台按批回调
     - 将满队临界区压到几条整数自增指令，同时确保持续满载时仍能在出队前观测到背压。
     - 若业务要求精确记录每一次丢弃发生时的调用栈或上下文，应由生产者直接检查 :c:func:`mote_post` 与 :c:func:`mote_send` 返回值，而非依赖批量钩子。
   * - 每个通知只消费一封邮箱消息
     - 保持邮箱消息与普通事件在 FIFO 中的全局先后顺序，防止高吞吐串口中断连续霸占前台导致其他事件饥饿。
     - 在高波特率串口突发峰值下，需要实测最短回调间隔、邮箱深度与队列深度的配比，以及 :c:enumerator:`MOTE_TOO_SMALL` 重取路径的最坏耗时。
   * - 内建端口要求整千赫时钟频率
     - 每毫秒周期数 ``CYCLES`` 为整数常量，无需分数分频器，关键路径只用 32 位商余，长期运行无舍入漂移。
     - 若硬件主频不能整除 1000，或板级方案进入会冻结 SysTick 的深睡模式，应改为编写基于独立连续时源（如 RTC 或低功耗定时器）的自建端口。
   * - 定时槽号由调用者静态分配
     - 让 ISR 的 :c:func:`mote_once` 覆盖与前台的 :c:func:`mote_stop` 共享同一把静态常量键，消除动态分配和跨槽按参数搜索。
     - 当多个独立业务流程复用同一个事件 ID 时，需要检查枚举规划是否能为每个并发请求分配稳定且互不冲突的槽号。

关于如何在本地和目标芯片上运行完整测试矩阵、核查 Flash 与 RAM 预算以及记录上板数据，请继续阅读 :doc:`/guides/testing_and_budget`。
关于全部公共接口和宏的精确规格，请查阅 :doc:`/reference/api` 与 :doc:`/reference/config_and_footprint`。
