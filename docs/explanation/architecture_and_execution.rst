协作式执行模型与单轮调度剖析
==============================

MoteOS v2 面向 2 KB RAM 和 16 KB Flash 级单片机设计。
在这类芯片上，抢占式实时操作系统为每个线程单独预留的任务栈和寄存器保存现场会迅速吞掉一半以上的静态内存。
MoteOS v2 选择单栈协作式事件内核，所有业务处理器在前台共享主栈，每次被派发后执行完当前步骤即返回。
中断服务程序只负责把外部事实写入队列、单次定时槽或邮箱，不直接运行复杂业务逻辑。

静态所有权与头文件 ABI 边界
--------------------------------

内核在编译期确立了四项硬约束，所有约束由构建选项和交叉链接脚本强制检验。

- 禁止动态内存分配，最终 ELF 符号表不包含 ``malloc`` 或 ``free``。
- 禁止可变长栈数组，所有翻译单元以 ``-Wvla`` 编译，确保每个函数的栈帧深度可静态统计。
- 禁止阻塞延时与独立汇编文件，仅在移植层使用最小的内联汇编实现临界区和低功耗等待。
- 禁止关键路径上的运行时 64 位软件除法，避免在 Cortex-M0+ 和 RV32E 上链接庞大的 64 位除法运行库。

为了在保持静态分配的同时隔离内部实现，公共头文件刻意拆分为两层。
业务源码只包含 ``moteos/include/mote.h``。
该头文件仅向前声明不透明类型 ``typedef struct mote mote_t;``，不引入任何芯片寄存器、厂商 SDK 或测试宏。
调用方通过指针传递 :c:type:`mote_t`，因此同一份业务代码无需修改即可在 Host、STM32 与 CH32V003 之间复用。

只有需要静态分配内核实例的源文件才包含 ``moteos/include/mote_storage.h``。
该头文件暴露 ``struct mote`` 的完整定义，让 C99 编译器在编译期计算实例尺寸，使应用可以直接写出 ``static mote_t os;``。
实例布局会随 ``moteos/include/mote_config.h`` 中的 :c:macro:`MOTE_QUEUE`、:c:macro:`MOTE_SLOTS` 和 :c:macro:`MOTE_MAIL` 变化，因此工程内所有翻译单元必须使用一致的配置宏，修改配置后必须全量重编。

应用静态拥有实例、只读事件表、邮箱缓冲区以及回调上下文，并保证它们在运行期间地址稳定。
禁止按值复制活动中的 :c:type:`mote_t` 实例。
在 32 位目标的默认配置下（16 项队列、8 个定时槽、启用邮箱），单个 :c:type:`mote_t` 实例占 308 B，其中环形队列占 128 B，定时槽表占 128 B，其余控制字段、时钟状态与对齐共占 52 B。
加上硬件端口中用于路由物理 SysTick 向量的 4 B 全局指针 ``owner``，默认固定拍内核的 RAM 占用为 312 B。

``struct mote`` 内部布局
----------------------------------------

``moteos/include/mote_storage.h`` 把队列、定时表、丢弃计数、邮箱事务和端口时钟状态全部收纳在同一个结构体中，没有分散在核心源码中的隐式全局运行状态。

.. code-block:: text

   struct mote (308 B on 32-bit default: MOTE_QUEUE=16, MOTE_SLOTS=8, MOTE_MAIL=1)
   +------------------------------------------------------------------------+
   | Dispatch & Drop Hook                                                   |
   |   table     : const mote_entry_t *   (read-only event table, 0..65535) |
   |   hook      : mote_hook_t            (foreground batch drop callback)  |
   |   hook_ctx  : void *                                                   |
   |   now       : uint32_t               (modular millisecond clock)       |
   |   total     : uint32_t               (cumulative 32-bit drop counter)  |
   |   batch     : uint32_t               (drops since last hook delivery)  |
   |   size      : uint16_t               (number of entries in table)      |
   |   last      : uint16_t               (event ID of most recent drop)    |
   |   head      : uint8_t                (FIFO pop index)                  |
   |   count     : uint8_t                (FIFO occupied count, 0..QUEUE)   |
   |   pending   : uint8_t                (1 when hook has unread batch)    |
   |   driving   : uint8_t                (1 while poll or sleep owns core) |
   +------------------------------------------------------------------------+
   | Mailbox Transaction Guard (#if MOTE_MAIL)                              |
   |   receiving : mote_box_t *           (non-NULL during mail handler)    |
   |   fault     : bool                   (latched on unconsumed mail)      |
   +------------------------------------------------------------------------+
   | Port Timebase Accounting (clock)                                       |
   |   span      : uint32_t               (current counter reload cycles)   |
   |   position  : uint32_t               (last sampled elapsed cycles)     |
   |   fraction  : uint32_t               (sub-ms remainder in cycles)      |
   +------------------------------------------------------------------------+
   | FIFO Ring Buffer: queue[MOTE_QUEUE]  (mote_event_t = { arg, id })      |
   |   [0] ... [head] ... [(head + count - 1) mod MOTE_QUEUE] ... [Q - 1]   |
   +------------------------------------------------------------------------+
   | Shared Timer Table: slots[MOTE_SLOTS]                                  |
   |   mote_slot_t = { due, period, arg, id, policy, active }               |
   +------------------------------------------------------------------------+

环形队列采用 ``head`` 与 ``count`` 组合，而非读指针与写指针。
因为 :c:macro:`MOTE_QUEUE` 的合法范围是 1 到 255，所以 ``count == 0`` 表示空，``count == MOTE_QUEUE`` 表示满，不需要浪费一个数组元素来区分满空状态，即使配置为 1 项队列也能正常工作。
索引计算封装在 ``moteos/src/mote.c`` 的 ``queue_index()`` 中。
先以 ``unsigned`` 宽度相加避免 8 位溢出，再根据容量特征分派两种回绕方式。
当 :c:macro:`MOTE_QUEUE` 是 2 的幂时，编译期直接退化为按位与 ``pos & (MOTE_QUEUE - 1)``。
当容量不是 2 的幂时，由于 ``head + offset`` 至多跨越一圈，``index_at()`` 只执行一次比较减法 ``pos >= limit ? pos - limit : pos``，全程不触发取模除法。

:c:func:`mote_init` 在清空 ``struct mote`` 之前会完整验证所有输入参数。
当启用 :c:macro:`MOTE_MAIL` 时，它会先扫描整张事件表，确认每个绑定邮箱的表项都具备非空处理器、非空数据区与长度区、合法的深度与格宽（各自 1 到 255）、足够的长度表项数（``entries >= depth``）以及按 32 位无符号乘法验证的字节容量（``bytes >= (uint32_t)depth * width``），同时拒绝多个表项共享同一个 :c:type:`mote_box_t`。
全部检查通过后，:c:func:`mote_init` 才将每个已绑定邮箱的 ``head`` 与 ``count`` 归零，按字节清零整个 ``struct mote``，再写入 ``table``、``size`` 与初始毫秒 ``start``。
因此首次初始化不依赖未初始化内存，重新初始化则要求外层先停掉所有中断生产源、解除硬件时基绑定并等待活动回调结束，确保实例处于静止状态。

:c:func:`mote_poll` 的三阶段执行流水线
----------------------------------------------------------

单步调度入口 :c:func:`mote_poll` 位于 ``moteos/src/mote.c``。
它严格按照先处理到期定时槽、再汇报丢弃批次、最后派发至多一条 FIFO 事件的顺序推进。
整个过程在临界区和解锁执行之间交替切分，既保证了元数据一致性，又限制了最长关中断时间。

.. code-block:: text

   mote_poll(m)
     |
     v
   [0. Entry Guard] lock -> (key != 0) ? MOTE_BUSY : claim(m) -> unlock
     |  (rejects masked-IRQ entry, latched fault, or re-entrant driving)
     v
   [1. Timers Stage] timers(m), visited = 0
     |  loop:
     |    lock -> mote_sync -> scan unvisited active slots
     |    pick max age = (now - due) <= INT32_MAX (tie-break: lowest slot)
     |    none left? -> unlock, break
     |    visited |= (1u << best)
     |    enqueue(id, arg, policy)
     |    update slot: period catch-up / RETRY now+1 / deactivate
     |    unlock  <--- ISRs can interleave here
     v
   [2. Drop Hook Stage]
     |  lock -> if (pending): copy total/batch/last, clear pending & batch
     |          unlock -> hook(m, total, batch, last, hook_ctx)
     v
   [3. Single FIFO Dispatch Stage]
     |  lock -> if (count > 0): pop 1 event, receiving = entry->box
     |          unlock -> entry->handler(m, id, arg, ctx)
     |          lock -> if (receiving != NULL): fault=true, MOTE_CORRUPT, CHECK
     v
   [Release] driving = 0 -> unlock -> return MOTE_OK / MOTE_EMPTY / MOTE_CORRUPT

以下按代码路径拆解四个关键环节。

入口守卫与驱动权抢占
~~~~~~~~~~~~~~~~~~~~

:c:func:`mote_poll` 先检验空指针，空指针返回 :c:enumerator:`MOTE_PARAM`。
随后调用 :c:func:`mote_lock` 取得调用前的中断屏蔽状态 ``key``，并执行 ``result = key ? MOTE_BUSY : claim(m)``。
根据 HAL 契约，``key == 0`` 代表进入前中断处于开启状态，非零代表调用者正处于关中断上下文。
在屏蔽中断的上下文中运行调度器会令所有用户回调失去中断响应，因此内核直接拒绝并返回 :c:enumerator:`MOTE_BUSY`。

当中断开启时，``claim(m)`` 依次检查两件事。
如果实例已因邮箱消费违约锁存错误（``m->fault`` 为真），返回 :c:enumerator:`MOTE_CORRUPT`。
如果 ``m->driving`` 已为 1（说明当前位于事件处理器或丢弃钩子的重入路径中），返回 :c:enumerator:`MOTE_BUSY`。
两项检查通过后，内核置位 ``m->driving = 1`` 并解锁，正式取得本轮驱动权。

阶段 1 的 ``timers()`` 逐槽提交循环
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

``timers()`` 在栈上维护一个局部无符号位图 ``unsigned visited = 0``，用来记录本轮已经处理过的槽号。
:c:macro:`MOTE_SLOTS` 的编译期上限设为 16，一方面为了控制 RAM 与扫描时间，另一方面保证了位掩码 ``1u << i`` 在 C99 规定的最小 16 位 ``unsigned`` 宽度下也绝不越界。

外层无限循环的每一趟都执行一次完整的加锁、采样、选槽、提交与解锁流程。
锁内先调用 ``time_locked(m)``，也就是调用 :c:func:`mote_sync` 同步硬件进度并读取最新 ``m->now``。
接着遍历 ``0`` 到 ``MOTE_SLOTS - 1``，跳过未激活以及在 ``visited`` 中已置位的槽，计算无符号模差 ``age = now - s->due``。
只要 ``age <= INT32_MAX``，该槽即已到期。
选择规则使用 ``best == MOTE_SLOTS || age > late``，因此逾期最久（``age`` 最大、原定截止时刻最早）的槽胜出。
如果两个槽在同一毫秒到期，它们的 ``age`` 相同，严格大于判断不会覆盖先选中的 ``best``，所以同刻到期项自动按槽号升序依次入队。

当某趟扫描找不到任何未访问的到期槽时，``timers()`` 解锁并返回 ``visited != 0``。
只要选中了 ``best``，内核就把该槽记入 ``visited``，调用 ``enqueue(m, s->id, s->arg, s->policy)`` 尝试入队，然后依据槽类型和结果更新槽状态。

- 周期槽（``s->period != 0``）无论入队成功还是满队丢弃，都将下次截止对齐到下一个相位点 ``s->due = now + (s->period - late % s->period)``。该公式的数学推导见 :doc:`/explanation/time_and_tickless`。
- 单次槽在策略为 :c:enumerator:`MOTE_RETRY` 且返回 :c:enumerator:`MOTE_FULL` 时不记丢弃，保持 ``s->active = 1``，并将 ``s->due = now + 1``。延后 1 ms 再试既延续了保留重试语义，又防止当前毫秒内反复空转。
- 其他单次槽（入队成功，或 :c:enumerator:`MOTE_DROP` 与 :c:enumerator:`MOTE_LATEST` 满队放弃）一律置 ``s->active = 0`` 释放该槽。

每次槽提交完成后循环立刻调用 :c:func:`mote_unlock`。
把锁粒度压缩到单槽级别，使高优先级外设 ISR 可以在槽与槽的间隙插队执行，不会被整张定时表的处理时间卡住。
因为每一趟都重新通过 ``time_locked(m)`` 获取新时刻，所以间隙中由 ISR 刚登记的远期计划不会拿旧 ``now`` 误判成已到期。
如果 ISR 在间隙中重新激活了一个本轮已标记在 ``visited`` 里的槽号，该槽会被跳过并留到下一轮 :c:func:`mote_poll`，从而保证每槽每轮至多尝试一次，防止高频自激把前台死锁在定时阶段。
在最坏情况下（全部 ``S`` 个槽同时到期），外层执行 ``S + 1`` 趟，其中 ``S`` 趟各扫描 ``S`` 个槽，因此单轮定时扫描的上界为 ``S^2`` 次槽检查（默认 8 槽为 64 次，16 槽上限为 256 次），最多伴随 ``S`` 次队列替换扫描。

阶段 2 的丢弃钩子批量上报
~~~~~~~~~~~~~~~~~~~~~~~~~~~~

``timers()`` 结束后，:c:func:`mote_poll` 重新加锁检查 ``m->pending``。
如果存在待报告的丢弃批次，内核在锁内将 ``m->total``、``m->batch`` 和 ``m->last`` 复制到局部变量，并立即清零 ``m->pending`` 与 ``m->batch``。
解锁后再调用 ``m->hook(m, total, batch, last, m->hook_ctx)``，并将本轮结果记为 :c:enumerator:`MOTE_OK`。

``pending`` 与 ``total`` 必须分离保存。
``m->total`` 和 ``m->batch`` 采用 32 位无符号模加，在长期高负载运行后可能回绕为 0。
如果仅凭计数非零判断是否需要回调，恰好回绕到 0 的那一轮会丢失报告。
独立维护 1 字节的 ``m->pending`` 标志后，只要在已注册钩子期间发生过至少一次容量拒绝，前台就一定会执行上报。

把钩子放在锁外运行，消除了用户日志或计数代码拉长中断屏蔽时间的风险。
把钩子放在 FIFO 出队之前执行，保证即便队列持续满载，应用也能在消费下一条事件前及时观察到背压。
钩子执行期间如果再次产生投递失败，新的丢弃会重新置位 ``m->pending``，留到下一轮 :c:func:`mote_poll` 报告，不会造成同轮递归。
:c:func:`mote_hook` 注册或替换钩子时要求 ``m->driving == 0``，在回调内调用会返回 :c:enumerator:`MOTE_BUSY`。注册时会清零 ``pending`` 与 ``batch``，仅从后续失败开始汇报，累计总数 ``m->total`` 保持连续。

阶段 3 的单次 FIFO 出队与违约检测
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

丢弃钩子返回后，内核再次加锁检查 ``m->count``。
若队列非空，从 ``m->queue[m->head]`` 弹出一条事件，将 ``m->count`` 减 1，并用 ``queue_index(m->head + 1)`` 推进队头。
在启用 :c:macro:`MOTE_MAIL` 的构建中，内核在解锁前设置 ``m->receiving = entry->box``。
普通事件的表项 ``box`` 为 ``NULL``，邮箱通知的表项 ``box`` 指向对应的 :c:type:`mote_box_t`。

解锁后，内核按表项调用 ``entry->handler(m, e.id, e.arg, entry->ctx)``，并把本轮状态置为 :c:enumerator:`MOTE_OK`。
处理器运行期间追加到队尾的新事件最早在下一轮被派发，避免单一事件链独占整个 CPU 时间片。
处理器返回后，内核重新加锁检查 ``m->receiving``。
正常情况下，邮箱通知处理器会成功调用一次 :c:func:`mote_receive`，该函数在取走消息后会把 ``m->receiving`` 置为 ``NULL``。
如果此时 ``m->receiving`` 依然非空，说明应用代码漏取了本通知对应的邮件。
内核随即设置 ``m->fault = true``，把返回值覆写为 :c:enumerator:`MOTE_CORRUPT`，并在 :c:macro:`MOTE_ASSERT` 开启时通过 ``CHECK(!m->receiving)`` 触发 :c:func:`mote_assert_fail`。

最后，内核清零 ``m->driving = 0`` 并解锁返回。
只要三个阶段中有任意一个完成了工作（处理过至少一个到期槽、执行过丢弃钩子、或派发了一条事件），返回值就是 :c:enumerator:`MOTE_OK`。
三者皆无时返回 :c:enumerator:`MOTE_EMPTY`。

队列替换语义与丢弃定义
----------------------

``enqueue()`` 统一服务于 :c:func:`mote_post`、:c:func:`mote_replace` 以及定时槽到期投递。
三种策略的行为差异只体现在遇到同 ID 事件和队列满载时的处理上。

- :c:enumerator:`MOTE_DROP` 直接向队尾追加。若队列已满，调用 ``drop()`` 累计一次丢弃并返回 :c:enumerator:`MOTE_FULL`。
- :c:enumerator:`MOTE_LATEST` 先从队尾向队头逆序扫描（通过剩余项计数 ``left`` 递减定位 ``queue_index(m->head + left - 1)``），覆盖找到的首个同 ID 事件的 ``arg`` 并保持其原队列位置不变。若队中不存在同 ID 项，则尝试尾插；若此时队满，累计一次丢弃并返回 :c:enumerator:`MOTE_FULL`。
- :c:enumerator:`MOTE_RETRY` 仅允许用于单次定时槽。满队时直接返回 :c:enumerator:`MOTE_FULL` 而不调用 ``drop()``，由 ``timers()`` 将该槽改排到 ``now + 1``。

例如队列已满且当前内容依次为 ``A1``、``B``、``A2``，此时调用 :c:func:`mote_replace` 传入 ``A3``。
逆序扫描首先命中队尾的 ``A2``，将其参数替换为 ``A3`` 并返回 :c:enumerator:`MOTE_OK`，消费顺序变为 ``A1``、``B``、``A3``，``A1`` 保持不变。
这种规则公开且唯一，不会在队列中间执行搬移。

内核对丢弃的定义非常严格。
只有通过全部参数校验、因队列或邮箱容量耗尽而最终被拒绝的投递才计入 ``m->total``。
校验失败（:c:enumerator:`MOTE_PARAM`）、主动取消或停止、替换覆盖成功、周期槽逾期跳过的历史节拍，以及仍在等待的 :c:enumerator:`MOTE_RETRY`，全部计零。

:c:func:`mote_sleep` 的锁内二次复查与 :c:func:`mote_loop`
--------------------------------------------------------------------------------------------------

低功耗调度中存在经典的丢唤醒竞态。
假设前台调用 :c:func:`mote_poll` 收到 :c:enumerator:`MOTE_EMPTY`，随后在准备执行 ``WFI`` 之前发生了一次外设中断，ISR 投递了新事件并退出。
如果前台直接休眠，CPU 会错过这个已经排在队列里的事件，直到下一个无关中断到来才醒来。

:c:func:`mote_sleep` 用持锁二次复查彻底关闭这个窗口。
它首先加锁，执行与 :c:func:`mote_poll` 相同的入口检查 ``key ? MOTE_BUSY : claim(m)``，确保只在开中断且非重入的前台执行。
取得驱动权后，在继续持锁的前提下调用 ``remaining = next_locked(m)``。
``next_locked()`` 先同步时钟，再遍历全部活动定时槽求最小剩余毫秒数。
若没有活动槽，它返回非零内部哨兵 ``0x80000000``；若有任意槽已经到期，它立即返回 ``0``。
紧接着内核检查组合条件 ``!m->count && !m->pending && remaining``。

- 三个条件同时满足时，表明队列为空、没有待报丢弃批次，且没有任何已到期定时槽。内核在依然持锁的状态下调用 :c:func:`mote_wait`，把最近剩余时间 ``remaining`` 交给端口。端口在屏蔽中断状态下执行硬件等待指令（如 ARM 的 ``WFI`` 或 CH32V 的 ``_WFE_()``），挂起中断仍能唤醒 CPU 而不会在休眠前被抢跑消费。唤醒并同步时基后，释放 ``m->driving`` 并解锁，此时硬件立即响应刚才唤醒 CPU 的外设 ISR。
- 只要三者有任意一项不满足，说明空轮到进睡之间刚有新工作到达，放弃等待，清零 ``m->driving``、解锁并返回 :c:enumerator:`MOTE_BUSY`。

将 :c:func:`mote_sleep` 从 :c:func:`mote_poll` 拆分出来，是为了让有特殊需求的应用可以在空轮后先运行自定义前台服务，再决定是否休眠。
标准应用直接调用 :c:func:`mote_loop`，其实现只有九行代码。
循环不断调用 :c:func:`mote_poll`，返回 :c:enumerator:`MOTE_EMPTY` 时尝试调用 :c:func:`mote_sleep`，返回 :c:enumerator:`MOTE_OK` 时立即进入下一轮，一旦遇到 :c:enumerator:`MOTE_CORRUPT` 或其他驱动错误码就立刻返回给调用者处理。

并发边界与邮箱事务原子性
------------------------

MoteOS v2 面向单核处理器运行，临界区通过保存和恢复中断屏蔽位实现，允许嵌套加锁，每层解锁只恢复自身保存的状态，并附带编译器内存屏障防止读写重排。
所有用户回调都在锁外执行。
不同执行上下文允许调用的接口边界如下表所示。

.. list-table:: 执行上下文权限边界
   :header-rows: 1
   :widths: 22 48 30

   * - 执行上下文
     - 允许的操作
     - 约束与原因
   * - 已被 HAL 锁覆盖的 ISR
     - :c:func:`mote_post`、:c:func:`mote_replace`、:c:func:`mote_send`、:c:func:`mote_once`、:c:func:`mote_cancel`、:c:func:`mote_now`、:c:func:`mote_next`、:c:func:`mote_drops`
     - 对活动周期槽调用 :c:func:`mote_once` 或 :c:func:`mote_cancel` 返回 :c:enumerator:`MOTE_BUSY`，防止中断误拆前台周期计划。NMI 与硬件故障异常不可调用内核。
   * - 事件处理器与丢弃钩子
     - 上述全部操作，外加 :c:func:`mote_every`、:c:func:`mote_restart`、:c:func:`mote_stop`；邮箱通知处理器可调用 :c:func:`mote_receive`
     - 运行时 ``m->driving == 1``，不可重入 :c:func:`mote_poll`、:c:func:`mote_sleep`、:c:func:`mote_loop` 或 :c:func:`mote_hook`。必须有界返回。
   * - 空闲前台
     - 全部运行期操作，包括 :c:func:`mote_hook`、:c:func:`mote_poll`、:c:func:`mote_sleep`、:c:func:`mote_loop`
     - 入口必须开启中断。:c:func:`mote_init` 另须在实例完全静止时调用。
   * - 时基中断与 HAL
     - :c:func:`mote_systick_irq`、:c:func:`mote_sync`、:c:func:`mote_wait`
     - 运行期唯一允许推进逻辑毫秒的路径。Host 测试端改用 :c:func:`mote_advance` 注入时间。

普通事件只借用 ``void *arg`` 指针，对象必须存活到所有相关定时槽、在队事件和正在执行的处理器全部结束。
当 ISR 需要传递局部栈上的接收字节或易失外设数据时，借用指针不再安全，此时需要使用事务邮箱。

邮箱机制依赖三项互相咬合的不变量来保证消息与通知一一对应。

1. **通知 ID 独占**。事件表中绑定了非空 ``box`` 的条目不满足内部校验函数 ``ordinary()``。因此 :c:func:`mote_post`、:c:func:`mote_replace`、:c:func:`mote_once` 与 :c:func:`mote_every` 都会直接拒绝该 ID 并返回 :c:enumerator:`MOTE_PARAM`。普通投递无法伪造邮箱通知，也无法用替换策略覆盖掉已有通知。
2. **箱与队列原子双提交**。:c:func:`mote_send` 在单次加锁区间内同时检验 ``!failed(m)``、邮箱游标未损坏（``head < depth && count <= depth``），以及 ``m->count < MOTE_QUEUE`` 和 ``b->count < b->depth``。只要邮箱或事件队列任一端满载，就记录一次丢弃并返回 :c:enumerator:`MOTE_FULL`，两边的原有数据原封不动。只有在两端都有余位时，才按字节拷贝消息内容（支持未对齐地址）、记录 ``b->lengths[tail]``、递增 ``b->count``，并向 FIFO 追加 ``arg = b`` 的通知。
3. **单通知单消费与违约锁存**。出队派发邮箱通知时，内核置位 ``m->receiving = entry->box``。处理器调用 :c:func:`mote_receive` 时，若缓冲容量 ``cap`` 小于消息长度 ``*len``，函数写出所需长度并返回 :c:enumerator:`MOTE_TOO_SMALL`，保留邮件和 ``m->receiving``，允许处理器在当次回调内换用更大的缓冲区重试。一旦拷贝成功，邮箱推进 ``head``、递减 ``count`` 并立刻把 ``m->receiving`` 清零，因此同一回调内第二次调用会返回 :c:enumerator:`MOTE_EMPTY`，下一封信必须等待下一条 FIFO 通知。若处理器返回时仍未成功收件，队列通知已经弹出而邮箱队头还在原地，两者从此错位。内核在重新加锁后立即检测到 ``m->receiving != NULL``，将 ``m->fault`` 锁存为 ``true``，拒绝一切后续驱动和投递，迫使应用停掉生产源、解绑时钟并静止调用 :c:func:`mote_init` 恢复一致状态。

关于邮箱的具体编码示例，参见 :doc:`/tutorial/04_mailbox_isr`。
关于完整 API 返回码定义，参见 :doc:`/reference/api`。
