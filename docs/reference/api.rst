C API 参考手册
==============

本页定义 MoteOS v2 全部公共 C99 符号的签名、参数校验、状态码条件与调用上下文。
所有声明与 ``moteos/include/mote.h``、``moteos/port/mote_systick.h``、``moteos/port/mote_hal.h`` 及 ``moteos/port/host/mote_port.h`` 保持一致。

头文件与包含边界
----------------

.. list-table::
   :header-rows: 1
   :widths: 30 22 48

   * - 头文件
     - 使用方
     - 职责
   * - ``moteos/include/mote.h``
     - 业务模块与驱动模块
     - 声明核心类型、状态码、调度策略、事件表宏与核心函数。不依赖 SDK 或寄存器头。
   * - ``moteos/include/mote_config.h``
     - 全部翻译单元
     - 定义队列容量、定时槽数量与功能开关默认值，并在编译期校验合法范围。由 ``mote.h`` 自动包含。
   * - ``moteos/include/mote_storage.h``
     - 静态分配实例的源文件
     - 暴露 ``struct mote`` 完整布局供编译器计算 ``sizeof(mote_t)``。应用不得直接读写其内部字段，也不得复制活动实例。
   * - ``moteos/port/mote_systick.h``
     - 板级启动与中断转发代码
     - 声明物理 SysTick 绑定、解绑与中断入口函数。
   * - ``moteos/port/mote_hal.h``
     - 端口实现文件
     - 声明内核依赖的 5 个 HAL 回调及内部断言宏 ``CHECK``。
   * - ``moteos/port/host/mote_port.h``
     - 主机测试与仿真程序
     - 声明单核主机模拟器状态 ``mote_host`` 与显式推进时钟函数 ``mote_advance``。

状态码总表
----------

所有带返回值的核心函数和绑定函数均返回 :c:type:`mote_status_t`。

.. list-table::
   :header-rows: 1
   :widths: 22 8 36 34

   * - 状态码
     - 枚举值
     - 含义
     - 产生接口
   * - :c:enumerator:`MOTE_OK`
     - ``0``
     - 操作成功。在 :c:func:`mote_poll` 中表示本轮执行了至少一项到期处理、丢弃钩子或事件处理器。
     - 全部返回 :c:type:`mote_status_t` 的接口
   * - :c:enumerator:`MOTE_EMPTY`
     - ``1``
     - 当前无待办工作，或邮箱无可接收消息（包含在非匹配通知回调外调用收信、同一通知内重复收信）。
     - :c:func:`mote_poll`、:c:func:`mote_receive`
   * - :c:enumerator:`MOTE_PARAM`
     - ``2``
     - 参数非法，包括空指针、越界槽号、未注册或类型不匹配的事件 ID、超界时间值、非法策略、邮箱描述符校验失败或同一邮箱重复绑定到多个表项。参数错误不修改已有状态。
     - 除 :c:func:`mote_loop` 外全部带校验的接口（:c:func:`mote_loop` 透传 :c:func:`mote_poll` 的错误）
   * - :c:enumerator:`MOTE_FULL`
     - ``3``
     - FIFO 队列或目标邮箱容量不足导致投递被拒绝，同时累计一次丢弃。
     - :c:func:`mote_post`、:c:func:`mote_replace`、:c:func:`mote_send`
   * - :c:enumerator:`MOTE_NOT_FOUND`
     - ``4``
     - 指定槽号合法，但该槽当前未处于活动状态。
     - :c:func:`mote_restart`、:c:func:`mote_cancel`、:c:func:`mote_stop`
   * - :c:enumerator:`MOTE_BUSY`
     - ``5``
     - 目标正被占用或入口条件冲突。包括实例正在驱动时重入驱动或注钩、关中断进入驱动或睡眠、用单次接口操作活动周期槽、存在待办工作时调用睡眠，或重复绑定物理 SysTick。
     - :c:func:`mote_hook`、:c:func:`mote_once`、:c:func:`mote_cancel`、:c:func:`mote_poll`、:c:func:`mote_sleep`、:c:func:`mote_loop`、:c:func:`mote_bind`
   * - :c:enumerator:`MOTE_TOO_SMALL`
     - ``6``
     - 接收缓冲区容量小于队头消息长度。函数写出所需字节数，消息保留在箱中，可在当次回调内重试。
     - :c:func:`mote_receive`
   * - :c:enumerator:`MOTE_CORRUPT`
     - ``7``
     - 检测到邮箱内部元数据损坏，或邮箱通知处理器返回时未消费当前消息并触发实例故障锁存。故障锁存后必须停掉生产源、解绑并重新调用 :c:func:`mote_init` 恢复。
     - 启用 :c:macro:`MOTE_MAIL` 时的 :c:func:`mote_post`、:c:func:`mote_replace`、:c:func:`mote_once`、:c:func:`mote_every`、:c:func:`mote_restart`、:c:func:`mote_cancel`、:c:func:`mote_stop`、:c:func:`mote_send`、:c:func:`mote_receive`、:c:func:`mote_poll`、:c:func:`mote_sleep`、:c:func:`mote_loop`

调用者权限矩阵
--------------

MoteOS 面向单核、单驱动者模型。
只有能被 :c:func:`mote_lock` 屏蔽的中断才可作为业务 ISR 调用内核接口，NMI 与硬件故障处理函数禁止调用任何内核接口。

.. list-table::
   :header-rows: 1
   :widths: 26 14 14 18 16 12

   * - 接口
     - 静止前台
     - 空闲前台
     - 事件处理器与钩子
     - HAL 屏蔽内 ISR
     - 时基 ISR
   * - :c:func:`mote_init`
     - 允许
     - 禁止
     - 禁止
     - 禁止
     - 禁止
   * - :c:func:`mote_bind`、:c:func:`mote_unbind`
     - 允许
     - 禁止
     - 禁止
     - 禁止
     - 禁止
   * - :c:func:`mote_poll`、:c:func:`mote_sleep`、:c:func:`mote_loop`
     - 允许（须开中断）
     - 允许（须开中断）
     - 禁止（返回 ``BUSY``）
     - 禁止
     - 禁止
   * - :c:func:`mote_hook`
     - 允许
     - 允许
     - 禁止（返回 ``BUSY``）
     - 禁止
     - 禁止
   * - :c:func:`mote_post`、:c:func:`mote_replace`
     - 允许
     - 允许
     - 允许
     - 允许
     - 禁止
   * - :c:func:`mote_send`
     - 允许
     - 允许
     - 允许
     - 允许
     - 禁止
   * - :c:func:`mote_receive`
     - 返回 ``EMPTY``
     - 返回 ``EMPTY``
     - 仅匹配邮箱处理器允许
     - 禁止
     - 禁止
   * - :c:func:`mote_once`、:c:func:`mote_cancel`
     - 允许
     - 允许
     - 允许
     - 允许
     - 禁止
   * - :c:func:`mote_every`、:c:func:`mote_restart`、:c:func:`mote_stop`
     - 允许
     - 允许
     - 允许
     - 禁止
     - 禁止
   * - :c:func:`mote_now`、:c:func:`mote_next`、:c:func:`mote_drops`
     - 允许
     - 允许
     - 允许
     - 允许
     - 禁止
   * - :c:func:`mote_systick_irq`
     - 禁止
     - 禁止
     - 禁止
     - 禁止
     - 允许

静止前台指所有业务中断与时基生产源均已关闭、物理时基已解绑、且没有任何回调处于执行中的状态。
空闲前台指实例已初始化、当前不处于 :c:func:`mote_poll` 或 :c:func:`mote_sleep` 内部、且中断处于开启状态的主循环上下文。

核心类型与宏
------------

以下符号定义于 ``moteos/include/mote.h``。

.. c:type:: mote_t

   不透明调度器实例类型，对应 ``typedef struct mote mote_t``。
   需要静态分配实例变量的源文件须包含 ``moteos/include/mote_storage.h``。
   应用须保证实例地址在运行期间稳定，且禁止对活动实例执行内存复制。

.. c:enum:: mote_status_t

   所有核心函数与端口绑定函数统一使用的状态枚举。

   .. c:enumerator:: MOTE_OK

      枚举值 ``0``。操作成功，或 :c:func:`mote_poll` 本轮推进了工作。

   .. c:enumerator:: MOTE_EMPTY

      枚举值 ``1``。本轮无到期槽、无待报钩子且队列为空，或邮箱无待收通知。

   .. c:enumerator:: MOTE_PARAM

      枚举值 ``2``。参数为空、越界、类型不匹配、策略非法或描述符校验失败。

   .. c:enumerator:: MOTE_FULL

      枚举值 ``3``。FIFO 队列或邮箱无空位，投递被拒绝并计入丢弃总数。

   .. c:enumerator:: MOTE_NOT_FOUND

      枚举值 ``4``。定时槽编号合法但当前未激活。

   .. c:enumerator:: MOTE_BUSY

      枚举值 ``5``。实例正在驱动、入口关中断、单次接口遇到活动周期槽、存在待办工作无法睡眠，或 SysTick 已被其他实例绑定。

   .. c:enumerator:: MOTE_TOO_SMALL

      枚举值 ``6``。:c:func:`mote_receive` 的目标缓冲区容量小于当前队头消息长度。

   .. c:enumerator:: MOTE_CORRUPT

      枚举值 ``7``。邮箱索引或长度元数据损坏，或邮箱处理器返回前漏收当前消息导致实例进入故障锁存。

.. c:enum:: mote_policy_t

   定时槽到期向 FIFO 投递事件时的满队处置策略。

   .. c:enumerator:: MOTE_RETRY

      枚举值 ``0``。仅可用于 :c:func:`mote_once`。到期且队列满时保留槽活动状态，将截止重设为本次同步时刻 ``now + 1`` 毫秒，不计入丢弃统计。:c:func:`mote_every` 拒绝该策略并返回 :c:enumerator:`MOTE_PARAM`。

   .. c:enumerator:: MOTE_DROP

      枚举值 ``1``。可用于单次和周期定时。到期且队列满时放弃本次投递并计入一次丢弃。

   .. c:enumerator:: MOTE_LATEST

      枚举值 ``2``。可用于单次和周期定时。到期时按 :c:func:`mote_replace` 规则从队尾向前覆盖首个同 ID 事件参数；队列满且无匹配项时放弃本次投递并计入一次丢弃。

.. c:struct:: mote_due_t

   :c:func:`mote_next` 输出的最近到期查询结果，对应 ``typedef struct { bool valid; uint32_t ms; } mote_due_t``。

   .. c:member:: bool valid

      为 ``false`` 表示当前没有任何活动定时槽；为 ``true`` 表示至少存在一个活动定时槽。

   .. c:member:: uint32_t ms

      当 ``valid`` 为 ``false`` 时固定为 ``0``。
      当 ``valid`` 为 ``true`` 时，``0`` 表示已有槽到期或逾期，正值（``1..2147483647``）表示距离最近未来截止的剩余毫秒数。

.. c:type:: void (*mote_handler_t)(mote_t *m, uint16_t id, void *arg, void *ctx)

   事件处理器函数指针类型。
   内核在释放临界区锁后调用处理器。
   处理器必须有界返回，不得阻塞等待。

   - ``m`` 为当前调度器实例指针。
   - ``id`` 为触发的事件 ID（即事件表下标）。
   - ``arg`` 为普通投递、替换或定时传入的借用参数；对于邮箱通知，内核传入对应 :c:struct:`mote_box_t` 指针。
   - ``ctx`` 为注册在 :c:struct:`mote_entry_t` 中的固定上下文指针。

.. c:type:: void (*mote_hook_t)(mote_t *m, uint32_t total, uint32_t batch, uint16_t last, void *ctx)

   前台丢弃观察器回调函数指针类型。
   当存在未报告丢弃批次时，:c:func:`mote_poll` 在处理完本轮到期定时槽之后、弹出下一条事件之前，于解锁状态下调用一次。

   - ``m`` 为当前调度器实例指针。
   - ``total`` 为自初始化以来的累计丢弃总数（32 位模加）。
   - ``batch`` 为本批次新增丢弃次数（32 位模加）。
   - ``last`` 为本批次最后一次被拒绝投递的事件 ID。
   - ``ctx`` 为调用 :c:func:`mote_hook` 时注册的上下文指针。

.. c:struct:: mote_box_t

   事务邮箱描述符，仅在 :c:macro:`MOTE_MAIL` 等于 ``1`` 时声明。
   每个邮箱只能绑定到一个实例的一个事件表项。
   实例活动期间，描述符及关联缓冲区由内核独占，应用不得直接读写。

   .. c:member:: uint8_t *data

      消息存储区首地址，字节容量不得小于 ``(uint32_t)depth * width``。

   .. c:member:: uint8_t *lengths

      每条消息的实际长度数组首地址，元素个数不得小于 ``depth``。

   .. c:member:: size_t bytes

      ``data`` 缓冲区的实际字节数，供 :c:func:`mote_init` 校验容量。

   .. c:member:: size_t entries

      ``lengths`` 数组的实际项数，供 :c:func:`mote_init` 校验容量。

   .. c:member:: uint16_t depth

      邮箱槽深度，合法范围为 ``1..255``。

   .. c:member:: uint16_t width

      单条消息最大字节宽度，合法范围为 ``1..255``。

   .. c:member:: uint8_t head

      内核维护的环形读指针。:c:func:`mote_init` 会将其清零。

   .. c:member:: uint8_t count

      内核维护的当前在箱消息数。:c:func:`mote_init` 会将其清零。

.. c:struct:: mote_entry_t

   只读事件表项结构。事件表数组下标即为事件 ID（``0..65535``）。
   ``handler`` 为 ``NULL`` 表示空洞，该 ID 视为未注册。

   .. c:member:: mote_handler_t handler

      事件处理函数指针，为 ``NULL`` 时表示该项未注册。

   .. c:member:: void *ctx

      传给处理器的静态上下文指针，允许为 ``NULL``。

   .. c:member:: mote_box_t *box

      仅在 :c:macro:`MOTE_MAIL` 等于 ``1`` 时存在。
      为 ``NULL`` 表示普通事件项；非 ``NULL`` 表示邮箱独占通知项，要求同一表项的 ``handler`` 非空且所有邮箱指针在表内互不重复。

.. c:macro:: MOTE_ENTRY(fn, ctx)

   普通事件表项初始化辅助宏。
   当 :c:macro:`MOTE_MAIL` 等于 ``1`` 时展开为 ``{fn, ctx, NULL}``；当 :c:macro:`MOTE_MAIL` 等于 ``0`` 时展开为 ``{fn, ctx}``。
   邮箱通知项不得使用此宏，须按 ``{handler, ctx, &box}`` 显式初始化。

核心函数
--------

实例初始化
~~~~~~~~~~

.. c:function:: mote_status_t mote_init(mote_t *m, const mote_entry_t *table, uint16_t count, uint32_t initial_ms)

   初始化或静止重置调度器实例。

   :param m: 目标实例指针，不可为 ``NULL``。
   :param table: 只读事件表首地址。当 ``count == 0`` 时允许为 ``NULL``；当 ``count > 0`` 时不可为 ``NULL``。应用须保证表及所有上下文在实例活动期内存活且地址不变。
   :param count: 事件表项数，合法范围为 ``0..65535``。
   :param initial_ms: 实例逻辑时钟初始毫秒值，可取任意 32 位无符号值。

   **校验与原子性**。
   函数先完成全表校验，全部通过后才清空已绑定邮箱的 ``head``、``count`` 游标与整个 ``*m`` 内存，并写入 ``table``、``count``、``initial_ms``。
   校验失败时返回 :c:enumerator:`MOTE_PARAM`，不改写实例及任何邮箱。
   当 :c:macro:`MOTE_MAIL` 等于 ``1`` 时，对所有 ``box != NULL`` 的表项校验以下条件：

   - ``table[i].handler != NULL``。
   - ``box->data != NULL`` 且 ``box->lengths != NULL``。
   - ``box->depth`` 在 ``1..255`` 之间，``box->width`` 在 ``1..255`` 之间。
   - ``box->entries >= box->depth`` 且 ``box->bytes >= (uint32_t)box->depth * box->width``。
   - 同一个 ``box`` 指针未出现在更小下标的表项中。

   **返回值**。本函数可能返回以下状态码：

   - :c:enumerator:`MOTE_OK` 表示初始化或重置成功，同时清除此前的故障锁存状态。
   - :c:enumerator:`MOTE_PARAM` 表示 ``m`` 为 ``NULL``、``count > 0`` 且 ``table == NULL``，或任一邮箱表项未通过上述校验。

   **调用上下文**。仅限静止前台。函数内部不加锁；再次初始化前须关闭全部中断源、解除硬件绑定、等待回调退出并回收未消费的借用参数。

事件投递与丢弃观测
~~~~~~~~~~~~~~~~~~

.. c:function:: mote_status_t mote_post(mote_t *m, uint16_t id, void *arg)

   向 FIFO 队尾追加一条普通事件。

   :param m: 实例指针。
   :param id: 已注册的普通事件 ID。空洞 ID 与绑定了邮箱的通知 ID 均被拒绝。
   :param arg: 借用参数指针，允许为 ``NULL``。调用者须保证其指向对象存活至对应处理器返回。

   **返回值**。本函数可能返回以下状态码：

   - :c:enumerator:`MOTE_OK` 表示事件已追加至队尾。
   - :c:enumerator:`MOTE_PARAM` 表示 ``m == NULL``、``id >= count``、表项处理器为空，或 ``id`` 绑定了邮箱。
   - :c:enumerator:`MOTE_FULL` 表示队列已满（``count == MOTE_QUEUE``）。累计丢弃数加一；若已注册钩子，则批次计数加一、记录 ``last = id`` 并置位待报标志。
   - :c:enumerator:`MOTE_CORRUPT` 表示启用 :c:macro:`MOTE_MAIL` 且实例已处于故障锁存状态。

   **调用上下文**。空闲前台、事件处理器、丢弃钩子或 HAL 屏蔽内 ISR。

.. c:function:: mote_status_t mote_replace(mote_t *m, uint16_t id, void *arg)

   按最新值语义向 FIFO 投递普通事件。

   :param m: 实例指针。
   :param id: 已注册的普通事件 ID。空洞 ID 与邮箱通知 ID 均被拒绝。
   :param arg: 新的借用参数指针，允许为 ``NULL``。

   锁内从队尾向队头逆序扫描队列。
   若找到首个同 ``id`` 项，则原地替换其 ``arg`` 并保持该项在 FIFO 中的原位置，即使队列已满也返回 :c:enumerator:`MOTE_OK`。
   若队内无同 ``id`` 项且队列有空位，则追加至队尾。
   若队内无同 ``id`` 项且队列已满，则记录一次丢弃并返回 :c:enumerator:`MOTE_FULL`。

   **返回值**。本函数可能返回以下状态码：

   - :c:enumerator:`MOTE_OK` 表示原地覆盖或尾插成功。
   - :c:enumerator:`MOTE_PARAM` 表示 ``m == NULL``、``id`` 未注册或 ``id`` 绑定了邮箱。
   - :c:enumerator:`MOTE_FULL` 表示队列满且未命中同 ``id`` 项，同时累计一次丢弃。
   - :c:enumerator:`MOTE_CORRUPT` 表示启用 :c:macro:`MOTE_MAIL` 且实例已故障锁存。

   **调用上下文**。空闲前台、事件处理器、丢弃钩子或 HAL 屏蔽内 ISR。

.. c:function:: mote_status_t mote_hook(mote_t *m, mote_hook_t hook, void *ctx)

   注册或解除前台丢弃观察器。

   :param m: 实例指针。
   :param hook: 观察器回调指针；传入 ``NULL`` 表示解除注册。
   :param ctx: 传给回调的上下文指针，允许为 ``NULL``。

   调用成功时立即清零待报告标志与当前批次计数，但保留累计丢弃总数。
   后续新发生的丢弃将按批次由 :c:func:`mote_poll` 报告。

   **返回值**。本函数可能返回以下状态码：

   - :c:enumerator:`MOTE_OK` 表示注册或解除成功。
   - :c:enumerator:`MOTE_PARAM` 表示 ``m == NULL``。
   - :c:enumerator:`MOTE_BUSY` 表示实例当前正在 :c:func:`mote_poll` 或 :c:func:`mote_sleep` 驱动中。

   **调用上下文**。仅限空闲前台。

.. c:function:: mote_status_t mote_drops(mote_t *m, uint32_t *total)

   读取实例自初始化以来的累计丢弃总数快照。

   :param m: 实例指针。
   :param total: 输出指针，接收 32 位模加累计值，不可为 ``NULL``。

   **返回值**。本函数可能返回以下状态码：

   - :c:enumerator:`MOTE_OK` 表示已写出累计丢弃总数。
   - :c:enumerator:`MOTE_PARAM` 表示 ``m == NULL`` 或 ``total == NULL``。

   **调用上下文**。空闲前台、事件处理器、丢弃钩子或 HAL 屏蔽内 ISR。

逻辑时钟与到期查询
~~~~~~~~~~~~~~~~~~

.. c:function:: mote_status_t mote_now(mote_t *m, uint32_t *ms)

   同步硬件时间并读取当前 32 位模逻辑毫秒时刻。

   :param m: 实例指针。
   :param ms: 输出指针，接收同步后的逻辑毫秒值，不可为 ``NULL``。

   函数在锁内先调用 :c:func:`mote_sync`，再读出 ``now``。

   **返回值**。本函数可能返回以下状态码：

   - :c:enumerator:`MOTE_OK` 表示已写出当前逻辑毫秒。
   - :c:enumerator:`MOTE_PARAM` 表示 ``m == NULL`` 或 ``ms == NULL``。

   **调用上下文**。空闲前台、事件处理器、丢弃钩子或 HAL 屏蔽内 ISR。

.. c:function:: mote_status_t mote_next(mote_t *m, mote_due_t *remaining)

   同步硬件时间并查询距离最近活动定时槽的剩余毫秒数。

   :param m: 实例指针。
   :param remaining: 输出结构指针，不可为 ``NULL``。

   锁内先调用 :c:func:`mote_sync`，再遍历全部 ``MOTE_SLOTS`` 个槽，按相对当前时刻的 32 位无符号模差 ``due - now`` 计算最近到期量。
   若无活动槽，写出 ``{false, 0}``；若已有槽到期或逾期（``due - now > INT32_MAX``），写出 ``{true, 0}``；否则写出 ``{true, 最小剩余毫秒}``。
   绝对截止可取任意 32 位值（含 ``0xFFFFFFFF``），但调用者须保证任一活动计划逾期量及两次调度服务间隔均小于 ``2147483648`` 毫秒。

   **返回值**。本函数可能返回以下状态码：

   - :c:enumerator:`MOTE_OK` 表示已写出查询结果。
   - :c:enumerator:`MOTE_PARAM` 表示 ``m == NULL`` 或 ``remaining == NULL``。

   **调用上下文**。空闲前台、事件处理器、丢弃钩子或 HAL 屏蔽内 ISR。

定时槽管理
~~~~~~~~~~

所有定时函数共享静态编号的定时槽数组（槽号 ``0 .. MOTE_SLOTS - 1``）。
定时登记返回 :c:enumerator:`MOTE_OK` 仅表示成功占用并配置了该槽，满队策略在到期入队时执行。
定时操作拒绝邮箱通知 ID。

.. c:function:: mote_status_t mote_once(mote_t *m, uint16_t slot, uint16_t id, void *arg, uint32_t ms, mote_policy_t policy)

   在指定槽安排一次延时事件，或原子覆盖该槽原有的单次计划。

   :param m: 实例指针。
   :param slot: 定时槽编号，合法范围为 ``0 .. MOTE_SLOTS - 1``。
   :param id: 已注册的普通事件 ID。
   :param arg: 借用参数指针，允许为 ``NULL``。
   :param ms: 相对当前同步时刻的延时毫秒数，合法范围为 ``1 .. 2147483647`` （即 ``INT32_MAX``）。
   :param policy: 满队策略，允许 :c:enumerator:`MOTE_RETRY`、:c:enumerator:`MOTE_DROP` 或 :c:enumerator:`MOTE_LATEST`。

   锁内同步时钟后将截止设为 ``now + ms``，周期设为 ``0``。
   若参数校验失败或槽中存在活动周期计划，原槽状态保持不变。

   **返回值**。本函数可能返回以下状态码：

   - :c:enumerator:`MOTE_OK` 表示单次计划登记或覆盖成功。
   - :c:enumerator:`MOTE_PARAM` 表示实例或普通事件 ID 非法、``slot >= MOTE_SLOTS``、``ms == 0`` 或 ``ms > INT32_MAX``，或 ``policy`` 非法。
   - :c:enumerator:`MOTE_BUSY` 表示指定槽当前正运行周期计划。
   - :c:enumerator:`MOTE_CORRUPT` 表示启用 :c:macro:`MOTE_MAIL` 且实例已故障锁存。

   **调用上下文**。空闲前台、事件处理器、丢弃钩子或 HAL 屏蔽内 ISR。

.. c:function:: mote_status_t mote_every(mote_t *m, uint16_t slot, uint16_t id, void *arg, uint32_t ms, mote_policy_t policy)

   在指定槽安排周期事件，或原子覆盖该槽原有的单次或周期计划。

   :param m: 实例指针。
   :param slot: 定时槽编号，合法范围为 ``0 .. MOTE_SLOTS - 1``。
   :param id: 已注册的普通事件 ID。
   :param arg: 借用参数指针，在周期停止且全部已入队事件执行完毕前须保持有效。
   :param ms: 周期长度（同时为首次延时），合法范围为 ``1 .. 2147483647`` 毫秒。
   :param policy: 满队策略，仅允许 :c:enumerator:`MOTE_DROP` 或 :c:enumerator:`MOTE_LATEST`。

   首次截止为 ``now + ms``。
   每次在 :c:func:`mote_poll` 中被服务时，内核只执行一次入队尝试，随后按 ``now + (period - late % period)`` 计算下一次截止（其中 ``late = now - due``），保持自首次截止起的相位，且不回补被跳过的中间拍。

   **返回值**。本函数可能返回以下状态码：

   - :c:enumerator:`MOTE_OK` 表示周期计划登记或覆盖成功。
   - :c:enumerator:`MOTE_PARAM` 表示实例或普通事件 ID 非法、``slot >= MOTE_SLOTS``、``ms == 0`` 或 ``ms > INT32_MAX``、``policy == MOTE_RETRY``，或 ``policy`` 为未知枚举值。
   - :c:enumerator:`MOTE_CORRUPT` 表示启用 :c:macro:`MOTE_MAIL` 且实例已故障锁存。

   **调用上下文**。空闲前台、事件处理器或丢弃钩子。禁止在 ISR 中调用。

.. c:function:: mote_status_t mote_restart(mote_t *m, uint16_t slot, uint32_t ms)

   从当前同步时刻重新计时一个活动定时槽，保留原有 ``id``、``arg`` 与 ``policy``。

   :param m: 实例指针。
   :param slot: 定时槽编号，合法范围为 ``0 .. MOTE_SLOTS - 1``。
   :param ms: 新的延时毫秒数，合法范围为 ``1 .. 2147483647``。若目标槽为周期计划，同时将其周期长度更新为 ``ms``。

   **返回值**。本函数可能返回以下状态码：

   - :c:enumerator:`MOTE_OK` 表示重设成功。
   - :c:enumerator:`MOTE_PARAM` 表示 ``m == NULL``、``slot >= MOTE_SLOTS``、``ms == 0`` 或 ``ms > INT32_MAX``。
   - :c:enumerator:`MOTE_NOT_FOUND` 表示指定槽当前未激活。
   - :c:enumerator:`MOTE_CORRUPT` 表示启用 :c:macro:`MOTE_MAIL` 且实例已故障锁存。

   **调用上下文**。空闲前台、事件处理器或丢弃钩子。禁止在 ISR 中调用。

.. c:function:: mote_status_t mote_cancel(mote_t *m, uint16_t slot)

   撤销指定槽中的活动单次计划。

   :param m: 实例指针。
   :param slot: 定时槽编号，合法范围为 ``0 .. MOTE_SLOTS - 1``。

   撤销仅作用于尚未入队的计划（含已到期但尚未被 :c:func:`mote_poll` 提交的槽），不影响已经进入 FIFO 的事件。

   **返回值**。本函数可能返回以下状态码：

   - :c:enumerator:`MOTE_OK` 表示单次计划已停止。
   - :c:enumerator:`MOTE_PARAM` 表示 ``m == NULL`` 或 ``slot >= MOTE_SLOTS``。
   - :c:enumerator:`MOTE_NOT_FOUND` 表示指定槽当前未激活。
   - :c:enumerator:`MOTE_BUSY` 表示指定槽当前运行的是周期计划，原计划保持运行。
   - :c:enumerator:`MOTE_CORRUPT` 表示启用 :c:macro:`MOTE_MAIL` 且实例已故障锁存。

   **调用上下文**。空闲前台、事件处理器、丢弃钩子或 HAL 屏蔽内 ISR。

.. c:function:: mote_status_t mote_stop(mote_t *m, uint16_t slot)

   停止指定槽中的任意活动计划（单次或周期）。

   :param m: 实例指针。
   :param slot: 定时槽编号，合法范围为 ``0 .. MOTE_SLOTS - 1``。

   停止仅清除槽活动标志，不移除已经进入 FIFO 的事件。

   **返回值**。本函数可能返回以下状态码：

   - :c:enumerator:`MOTE_OK` 表示计划已停止。
   - :c:enumerator:`MOTE_PARAM` 表示 ``m == NULL`` 或 ``slot >= MOTE_SLOTS``。
   - :c:enumerator:`MOTE_NOT_FOUND` 表示指定槽当前未激活。
   - :c:enumerator:`MOTE_CORRUPT` 表示启用 :c:macro:`MOTE_MAIL` 且实例已故障锁存。

   **调用上下文**。空闲前台、事件处理器或丢弃钩子。禁止在 ISR 中调用。

事务邮箱
~~~~~~~~

以下两个函数仅在 :c:macro:`MOTE_MAIL` 等于 ``1`` 时声明和编译。

.. c:function:: mote_status_t mote_send(mote_t *m, uint16_t id, const void *src, size_t len)

   按字节深拷贝变长消息至目标邮箱，并在同一临界区内向 FIFO 提交对应通知。

   :param m: 实例指针。
   :param id: 已绑定 :c:struct:`mote_box_t` 的邮箱通知事件 ID。
   :param src: 源数据首地址，不可为 ``NULL``。调用者须保证该区间有效、与内核缓冲区互不重叠且调用期间无并发写入。
   :param len: 写入字节数，合法范围为 ``1 .. box->width``。

   内核在同一锁内检查实例故障标志、邮箱索引完好性、FIFO 空位与邮箱空位。
   仅当队列与邮箱同时有空位时，才拷贝字节、记录长度并同时递增邮箱计数和 FIFO 计数。
   任一端容量不足均回滚为空操作，仅累计一次丢弃并返回 :c:enumerator:`MOTE_FULL`。

   **返回值**。本函数可能返回以下状态码：

   - :c:enumerator:`MOTE_OK` 表示消息与通知均已原子提交。
   - :c:enumerator:`MOTE_PARAM` 表示 ``m == NULL``、``id`` 未注册、表项未绑定邮箱、``src == NULL``、``len == 0`` 或 ``len > box->width``。
   - :c:enumerator:`MOTE_FULL` 表示 FIFO 已满或目标邮箱已满，同时累计一次丢弃。
   - :c:enumerator:`MOTE_CORRUPT` 表示实例已故障锁存，或目标邮箱 ``head >= depth``、``count > depth``。

   **调用上下文**。空闲前台、事件处理器、丢弃钩子或 HAL 屏蔽内 ISR。

.. c:function:: mote_status_t mote_receive(mote_t *m, uint16_t id, void *dst, size_t capacity, uint8_t *len)

   在匹配的邮箱通知处理器中取出当前对应的一条消息。

   :param m: 实例指针。
   :param id: 当前正在执行的邮箱通知事件 ID。
   :param dst: 目标接收缓冲区首地址，不可为 ``NULL``。
   :param capacity: ``dst`` 可容纳的最大字节数。
   :param len: 输出指针，不可为 ``NULL``。在返回 :c:enumerator:`MOTE_OK` 或 :c:enumerator:`MOTE_TOO_SMALL` 时写入队头消息的实际字节长度。

   每次邮箱通知对应且仅对应一次成功收信。
   当 ``capacity`` 小于消息实际长度时，函数向 ``*len`` 写入所需字节数并返回 :c:enumerator:`MOTE_TOO_SMALL`，不推进邮箱读指针，允许处理器在同一回调内更换足够大的缓冲区立即重试。
   若邮箱通知处理器返回前未完成一次成功接收，:c:func:`mote_poll` 会将实例置入故障锁存并返回 :c:enumerator:`MOTE_CORRUPT`。开启 :c:macro:`MOTE_ASSERT` 时，内核会先触发 :c:func:`mote_assert_fail`。

   **返回值**。本函数可能返回以下状态码：

   - :c:enumerator:`MOTE_OK` 表示消息已按字节复制到 ``dst``，实际长度写入 ``*len``，邮箱队头前进一格并结束本次待收状态。
   - :c:enumerator:`MOTE_PARAM` 表示 ``m == NULL``、``id`` 未注册、表项未绑定邮箱、``dst == NULL`` 或 ``len == NULL``。
   - :c:enumerator:`MOTE_EMPTY` 表示当前不在该邮箱对应的通知处理器中，或本条通知已被成功接收过一次。
   - :c:enumerator:`MOTE_TOO_SMALL` 表示 ``capacity`` 小于队头消息长度，所需长度已写入 ``*len``，原消息保留。
   - :c:enumerator:`MOTE_CORRUPT` 表示邮箱 ``head``、``count`` 或队头长度字段（``0`` 或大于 ``width``）损坏。

   **调用上下文**。仅限对应邮箱通知处理器内部。

调度驱动
~~~~~~~~

.. c:function:: mote_status_t mote_poll(mote_t *m)

   执行一轮协作式调度，每轮至多执行一次丢弃钩子与一条事件处理器。

   :param m: 实例指针。

   入口锁内检查中断必须处于开启状态（:c:func:`mote_lock` 返回 ``0``），且实例未故障锁存、未处于驱动中。
   取得驱动权后严格按以下顺序执行：

   1. **处理到期定时槽**。循环加锁并调用 :c:func:`mote_sync`，从本轮未访问的活动槽中选取当前逾期量最大（同刻按槽号升序）的一项，按槽策略尝试入队并更新或停用该槽，标记该槽已访问后解锁。直至无未访问的到期槽结束，至多循环 ``MOTE_SLOTS`` 次。本轮若触发过至少一个槽，结果记为 :c:enumerator:`MOTE_OK`。
   2. **报告丢弃批次**。加锁检查待报标志；若置位且钩子非空，取出 ``total``、``batch``、``last``，清零待报标志与 ``batch``，解锁调用一次 :c:type:`mote_hook_t`，结果记为 :c:enumerator:`MOTE_OK`。钩子内新产生的丢弃留至下一轮报告。
   3. **派发至多一条事件**。加锁检查队列非空；若非空，弹出队头一项，递减 ``count`` 并推进 ``head``，若启用 :c:macro:`MOTE_MAIL` 则将 ``receiving`` 设为该表项的 ``box``，解锁后调用事件处理器，结果记为 :c:enumerator:`MOTE_OK`。处理器内新投递的事件最早于下一轮执行。
   4. **收信完整性校验与释放驱动权**。加锁检查 ``receiving`` 是否仍非空（仅在 :c:macro:`MOTE_MAIL` 等于 ``1`` 时执行）；若非空，置位实例故障锁存、将返回值改为 :c:enumerator:`MOTE_CORRUPT` 并执行断言检查。最后清除驱动标志并解锁返回。

   **返回值**。本函数可能返回以下状态码：

   - :c:enumerator:`MOTE_OK` 表示本轮至少执行过一个到期槽、一次丢弃钩子或一条事件处理器，且无故障。
   - :c:enumerator:`MOTE_EMPTY` 表示本轮无到期槽、无待报钩子且 FIFO 为空。
   - :c:enumerator:`MOTE_PARAM` 表示 ``m == NULL``。
   - :c:enumerator:`MOTE_BUSY` 表示入口已屏蔽中断，或当前实例正处于驱动中（例如在处理器或钩子内重入）。
   - :c:enumerator:`MOTE_CORRUPT` 表示启用 :c:macro:`MOTE_MAIL` 时实例已故障锁存，或本轮邮箱处理器返回前未消费消息。

   **调用上下文**。仅限开中断的空闲前台。

.. c:function:: mote_status_t mote_sleep(mote_t *m)

   在无即时待办工作时通过 HAL 进入一次低功耗等待。

   :param m: 实例指针。

   入口锁内检查中断处于开启状态、实例未故障锁存且未在驱动中。
   随后在锁内同步时钟并计算最近期限 ``remaining``。
   仅当队列为空（``count == 0``）、无待报丢弃（``pending == 0``）且 ``remaining != 0`` （无已到期槽）时，持锁调用 :c:func:`mote_wait`。
   否则直接释放驱动权并返回 :c:enumerator:`MOTE_BUSY`。

   **返回值**。本函数可能返回以下状态码：

   - :c:enumerator:`MOTE_OK` 表示已调用 :c:func:`mote_wait` 并完成一次等待返回。
   - :c:enumerator:`MOTE_PARAM` 表示 ``m == NULL``。
   - :c:enumerator:`MOTE_BUSY` 表示入口已关中断、实例正在驱动、队列非空、存在待报丢弃或已有定时槽到期。
   - :c:enumerator:`MOTE_CORRUPT` 表示启用 :c:macro:`MOTE_MAIL` 且实例已故障锁存。

   **调用上下文**。仅限开中断的空闲前台。

.. c:function:: mote_status_t mote_loop(mote_t *m)

   运行无限事件主循环，仅在遇到驱动错误时返回。

   :param m: 实例指针。

   循环调用 :c:func:`mote_poll`。
   返回 :c:enumerator:`MOTE_OK` 时立即进入下一轮；返回 :c:enumerator:`MOTE_EMPTY` 时调用一次 :c:func:`mote_sleep` 后继续循环；返回其他状态码时立即向调用者原样返回该错误码。

   **返回值**。本函数仅在出错时返回以下状态码：

   - :c:enumerator:`MOTE_PARAM` 表示 ``m == NULL``。
   - :c:enumerator:`MOTE_BUSY` 表示入口已关中断或实例已在驱动中。
   - :c:enumerator:`MOTE_CORRUPT` 表示启用 :c:macro:`MOTE_MAIL` 且实例已故障锁存或处理器漏收邮件。

   **调用上下文**。仅限开中断的空闲前台。

片上 SysTick 绑定接口
---------------------

以下函数声明于 ``moteos/port/mote_systick.h``，由 ``moteos/port/mote_port.c`` 实现。
单个物理 SysTick 在同一时刻只能绑定一个 :c:type:`mote_t` 实例。

.. c:function:: mote_status_t mote_bind(mote_t *m)

   将片上物理 SysTick 绑定到指定实例并启动第一拍 1 ms 定时。

   :param m: 已通过 :c:func:`mote_init` 初始化的实例指针，不可为 ``NULL``。

   锁内检查全局路由指针未占用后，登记该实例、停止旧计数、清除硬件计数标志与挂起中断、设置段长为 ``MOTE_HZ / 1000u`` 并启动定时器。
   在 CH32V 目标上，调用者须在绑定后另行调用 ``NVIC_EnableIRQ(SysTick_IRQn)`` 使能中断线。

   **返回值**。本函数可能返回以下状态码：

   - :c:enumerator:`MOTE_OK` 表示绑定并启动成功。
   - :c:enumerator:`MOTE_PARAM` 表示 ``m == NULL``。
   - :c:enumerator:`MOTE_BUSY` 表示物理 SysTick 已绑定到某个实例。

   **调用上下文**。静止前台，且须在关闭全部业务生产中断时执行。

.. c:function:: void mote_unbind(void)

   停止片上物理 SysTick 并解除当前实例绑定。

   若当前存在已绑定实例，锁内依次停表、调用 :c:func:`mote_sync` 完成末次时间结算、清除硬件标志与挂起中断、将实例段长清零并置空全局路由指针。
   未绑定状态下调用为空操作。

   **调用上下文**。静止前台。调用前须停止业务生产源并等待所有事件处理器退出。

.. c:function:: void mote_systick_irq(void)

   片上 SysTick 中断服务分发入口。

   锁内检查存在已绑定实例时，调用 :c:func:`mote_sync` 结算硬件计数器进度。
   当 :c:macro:`MOTE_VECTOR_ENABLE` 为 ``1`` （默认配置）时，``mote_port.c`` 提供的强符号 ``SysTick_Handler`` 自动调用本函数。
   当 :c:macro:`MOTE_VECTOR_ENABLE` 为 ``0`` 时，应用自有的唯一 SysTick 中断入口必须调用本函数一次，且不得同时手工累加时间。

   **调用上下文**。仅限物理 SysTick 中断服务函数。

硬件抽象层（HAL）契约
---------------------

以下函数声明于 ``moteos/port/mote_hal.h``，由内置片上端口 ``moteos/port/mote_port.c``、主机端口 ``moteos/port/host/host.c`` 或自定义板级端口静态实现。
关于自定义移植步骤，参阅 :doc:`/guides/porting`。

.. c:function:: uint32_t mote_lock(mote_t *m)

   进入临界区，屏蔽所有可能调用 MoteOS API 的中断并提供编译器内存屏障。

   :param m: 当前实例指针。

   **返回值**。返回进入前的原始中断屏蔽状态编码。约定返回 ``0`` 必须表示进入前中断已开启，非零表示进入前中断已屏蔽。
   内置 Cortex-M 端口返回 ``PRIMASK``；内置 CH32V 端口编码 ``mstatus`` 的 ``0x88`` 位组，开中断返回 ``0``；主机端口返回并置位 ``mote_host.mask``。

.. c:function:: void mote_unlock(mote_t *m, uint32_t saved)

   退出临界区，按 ``saved`` 精确恢复进入 :c:func:`mote_lock` 之前的屏蔽状态并提供编译器内存屏障。

   :param m: 当前实例指针。
   :param saved: 配对的 :c:func:`mote_lock` 返回值。嵌套退出不得提前开启外层已屏蔽的中断。

.. c:function:: void mote_sync(mote_t *m)

   在已持锁状态下采样硬件计数器并推进 ``m->now`` 与 ``m->clock``。

   :param m: 当前实例指针。

   调用者保证进入时已持有 :c:func:`mote_lock`。
   内置固定拍端口（:c:macro:`MOTE_TICKLESS` 为 ``0``）在 ``span != 0`` 且计数回绕标志置位时将 ``m->now`` 加一，未满毫秒余数留在硬件计数器内。
   内置长拍端口（:c:macro:`MOTE_TICKLESS` 为 ``1``）采用双读标志与位置消除跨界竞态，将本次增量与 ``m->clock.fraction`` 相加后按每毫秒周期数做 32 位商余运算更新 ``m->now`` 和余数。
   主机端口实现为空操作。

.. c:function:: void mote_wait(mote_t *m, uint32_t remaining)

   在已持锁状态下等待外部中断或定时闹钟唤醒，返回时必须继续保持锁状态。

   :param m: 当前实例指针。
   :param remaining: 距离最近活动定时槽的剩余毫秒数（``1 .. 2147483647``）；若当前无任何活动定时槽，传入 ``0x80000000u``。

   仅由 :c:func:`mote_sleep` 在确认队列空、无待报丢弃且无已到期槽后调用。
   内置片上端口在实例未绑定（``clock.span == 0``）时直接返回；固定拍执行等待后同步；长拍先停表同步并按安全上限和 :c:macro:`MOTE_MIN_CYCLES` 装载长段，唤醒后停表同步并恢复 1 ms 固定拍。
   若底层芯片等待序列临时开放中断，端口须在等待前提交完整时钟状态并在返回前重新关中断再同步。

.. c:function:: void mote_assert_fail(void)

   内部不变量断言失败回调，仅在 :c:macro:`MOTE_ASSERT` 等于 ``1`` 时声明与调用。

   触发点包括入队前的队列上界断言与 :c:func:`mote_poll` 结束时的邮箱漏收断言，触发时实例处于持锁状态。
   ``moteos/port/mote_port.c`` 提供弱符号默认实现（死循环驻留），板级可提供强符号覆盖；主机端口调用 ``abort()`` 终止进程。

主机模拟端口接口
----------------

以下符号声明于 ``moteos/port/host/mote_port.h``，由 ``moteos/port/host/host.c`` 实现，用于无硬件环境下的确定性单步与抢占交错测试。

.. c:struct:: mote_host_t

   单核主机模拟器全局控制与观测状态结构。

   .. c:member:: uint32_t mask

      当前模拟中断屏蔽标志。``0`` 表示开中断，非零表示关中断。

   .. c:member:: uint32_t unlocks

      自清零以来发生的最外层解锁（``saved == 0``）累计次数。

   .. c:member:: uint32_t at

      指定触发一次性模拟 ISR ``pending`` 的目标 ``unlocks`` 计数值。

   .. c:member:: uint32_t sleeps

      累计进入 :c:func:`mote_wait` 的次数。

   .. c:member:: uint32_t alarm

      最近一次调用 :c:func:`mote_wait` 收到的 ``remaining`` 参数值；无活动定时槽时为 ``0x80000000u``。

   .. c:member:: void (*pending)(mote_t *)

      一次性模拟 ISR 回调指针。当 :c:func:`mote_unlock` 恢复 ``saved == 0`` 且自增后的 ``unlocks == at`` 时，端口先将 ``pending`` 清空为 ``NULL``，再调用该函数一次。

   .. c:member:: void (*wake)(mote_t *)

      可选唤醒钩子指针。非 ``NULL`` 时在 :c:func:`mote_wait` 内持锁调用，用于模拟等待期间推进时间或注入中断事件。

.. c:var:: mote_host_t mote_host

   主机模拟端口导出的全局状态实例，默认零初始化。测试前由测试代码按需清零和配置。

.. c:function:: void mote_advance(mote_t *m, uint32_t ms)

   显式推进主机实例的逻辑毫秒时钟。

   :param m: 目标实例指针。
   :param ms: 前进的毫秒数，按 32 位无符号算术累加至 ``m->now``。

   函数内部使用 :c:func:`mote_lock` 与 :c:func:`mote_unlock` 保护对 ``m->now`` 的更新。
