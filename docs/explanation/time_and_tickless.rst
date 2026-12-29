模时钟算术、SysTick 结算与 Tickless 分段睡眠
==============================================================

嵌入式内核的时间子系统需要同时解决三个互相拉扯的问题。
第一，32 位毫秒计数器约 49.71 天就会回绕一次，回绕前后不能产生任何比较错误或哨兵冲突。
第二，低端 MCU 缺乏硬件 64 位除法器，所有周期追赶与硬件周期换算都必须停留在 32 位算术内。
第三，开启 Tickless 长拍睡眠后，读时、早醒、停表重装和迟到的硬件中断会并发访问同一个物理计时器，记账逻辑必须消除重复入账和漏计。

MoteOS v2 将逻辑时钟与硬件采样彻底解耦。
核心层 ``moteos/src/mote.c`` 只操作无符号 32 位毫秒，端口层 ``moteos/port/mote_port.c`` 通过单一结算入口 :c:func:`mote_sync` 把硬件计数器的增量转换为整毫秒与周期余数。

32 位模时钟与半圈判定规则
----------------------------

内核逻辑时刻 ``m->now`` 是 ``uint32_t`` 毫秒计数器，按模 ``2^32`` 自然递增。
定时槽的绝对截止时刻 ``s->due`` 可以取 ``0x00000000`` 到 ``0xFFFFFFFF`` 之间的任意 32 位值。
与 v1 把 ``0xFFFFFFFF`` 兼作空槽哨兵 ``MOTE_TICK_NONE`` 不同，v2 用独立结构体 :c:type:`mote_due_t` 对外表达是否存在未来计划，其字段为 ``bool valid`` 与 ``uint32_t ms``。
在 ``moteos/src/mote.c`` 内部，``next_locked()`` 用相对距离哨兵 ``UINT32_C(0x80000000)``，即 ``INT32_MAX + 1``，表示当前没有活动定时槽。
因为任何合法剩余距离都不会超过 ``INT32_MAX``，所以绝对截止时刻 ``0xFFFFFFFF`` 不再有任何特殊含义，回绕边界完全平滑。

时间先后关系建立在无符号模减法的半圈规则上。
:c:func:`mote_once`、:c:func:`mote_every` 与 :c:func:`mote_restart` 都将合法的延时和周期限制在 ``1`` 到 ``2147483647`` ms（约 24.85 天）之间。
当判断槽 ``s`` 在当前时刻 ``now`` 是否到期时，内核计算无符号模差 ``age = now - s->due``。

.. code-block:: text

                     due (0)
                      ^
            Future    |    Past / Overdue
      (delta <= 2^31-1)   (age <= 2^31-1)
                      |
                      v
                 due + 2^31

- 若 ``age <= INT32_MAX``，即 ``0 <= age <= 2147483647``，说明 ``now`` 已经到达或越过 ``s->due``，该槽到期，``age`` 即为逾期毫秒数。
- 若 ``age > INT32_MAX``，说明 ``s->due`` 仍在未来半圈内，距离到期还剩 ``delta = s->due - now`` ms（满足 ``1 <= delta <= 2147483647``）。

半圈规则隐含一条必须遵守的系统不变式。
任意激活槽从到期到被前台扫描服务的最大逾期量，以及相邻两次时钟同步之间的时间间隔，都必须严格小于半圈（``2^31`` ms，约 24.85 天）。
如果系统停滞超过半圈，原本的未来时刻会折叠到过去半圈，原本的逾期项也会折叠成未来项。
端口层为维护时基而执行的长睡唤醒不能替代前台调用 :c:func:`mote_poll`。
一旦系统停机超出可观测范围，必须停止生产源并重新初始化时基，禁止在运行期向后倒拨时钟。

周期相位追赶公式与 32 位算术
--------------------------------

周期定时槽到期后，如果简单采用 ``s->due = now + s->period``，每次前台调度延迟或队列阻塞都会让下一次截止时刻整体后移，长期运行产生不可控的相位漂移。
如果在到期时用 ``while`` 循环反复加 ``s->period`` 直到越过 ``now``，一旦系统经历长时间阻塞，单次扫描就可能消耗大量循环，甚至需要额外的追赶上限配置。

``moteos/src/mote.c`` 中的 ``timers()`` 使用一步到位的模取余公式直接跳到下一个相位点。

.. code-block:: c

   s->due = now + (s->period - late % s->period);

设原定相位网格为 ``due_0 + k * P``，其中 ``P = period``。
当前处理时刻可写为 ``now = due_0 + late``，其中 ``late = now - due_0`` 且 ``0 <= late <= 2^31 - 1``。
按带余除法分解 ``late = q * P + r``，余数 ``r = late % P`` 满足 ``0 <= r < P``。
因此严格大于当前时刻 ``now`` 的下一个对齐网格点满足以下恒等式。

.. code-block:: text

   next_due = due_0 + (q + 1) * P
            = (due_0 + q * P + r) + (P - r)
            = now + (P - late % P)

增量 ``P - late % P`` 的取值范围严格落在 ``1`` 到 ``P`` 之间，永远是合法的正半圈增量，再通过 32 位无符号模加叠加到 ``now`` 上，跨过 ``0xFFFFFFFF`` 回绕边界时同样精确。
无论中间错过了多少个节拍，本轮 ``timers()`` 只尝试向 FIFO 投递一次，不制造追赶风暴。

以下两个算例展示了该公式在非整倍和整倍逾期下的结果。

- **非整倍逾期**。设 ``period = 10``、原定 ``due = 10``，前台直到 ``now = 23`` 才扫描到该槽。此时 ``late = 23 - 10 = 13``，``late % 10 = 3``，下一次增量为 ``10 - 3 = 7``，于是新截止时刻为 ``23 + 7 = 30``。错过的 20 这一拍不再补发，下一拍严格落回 10 的倍数网格。
- **整倍逾期**。同样 ``period = 10``、原定 ``due = 10``，前台在 ``now = 30`` 才处理。此时 ``late = 30 - 10 = 20``，``late % 10 = 0``，下一次增量为 ``10 - 0 = 10``，新截止时刻为 ``30 + 10 = 40``，不会停留在已过期的 30 上导致重复触发。

公式中的 ``late`` 和 ``s->period`` 都是 ``uint32_t``，在目标芯片上最多触发 32 位无符号取余（Cortex-M0+ 调用 ``__aeabi_uidivmod``，RV32E 调用 ``__umodsi3``），完全不引入 64 位软件除法。

固定 1 ms 拍与 Tickless 长拍对比
------------------------------------------------

``moteos/port/mote_port.c`` 用一套统一架构同时支持固定拍与 Tickless 两种模式，通过编译期开关 :c:macro:`MOTE_TICKLESS` 选择。
两种模式共享两条前提。

1. **整千赫频率约束**。编译期强制检查 ``MOTE_HZ % 1000 == 0``，定义每毫秒周期数常量 ``CYCLES = MOTE_HZ / 1000u``，并验证 ``2 <= CYCLES <= MOTE_MAX_CYCLES``。运行期间时钟频率保持固定，换算只需整数 ``CYCLES``。改变主频前必须先调用 :c:func:`mote_unbind` 停表结算。
2. **单一所有权与单一结算入口**。静态指针 ``owner`` 将唯一的物理 SysTick 中断绑定到一个 :c:type:`mote_t` 实例，禁止重复绑定（返回 :c:enumerator:`MOTE_BUSY`）。运行期间，:c:func:`mote_now`、定时登记、到期扫描、睡前复查、唤醒追平以及 :c:func:`mote_systick_irq` 全部通过锁内调用 :c:func:`mote_sync` 推进逻辑毫秒。

两种模式的核心区别在于未满 1 ms 的周期余数存放在哪里。

- **固定 1 ms 拍**，对应 :c:macro:`MOTE_TICKLESS` 为 0。硬件计数器在 :c:func:`mote_bind` 时一次性装载 ``CYCLES`` 周期，此后永不切段、永不重装。不足 1 ms 的周期余数一直留在硬件计数寄存器内部，RAM 中的 ``m->clock.position`` 和 ``m->clock.fraction`` 不参与运算。:c:func:`mote_sync` 只需检查 ``if (m->clock.span && timer_wrap()) { ++m->now; }``。这种模式实现最简、零切段盲区、端口 Flash 体积小（Cortex-M0+ 仅 264 B，Cortex-M3 仅 216 B），代价是系统空闲时每 1 ms 仍会被 SysTick 中断唤醒一次。
- **Tickless 长拍**，对应 :c:macro:`MOTE_TICKLESS` 为 1。系统活跃期间同样运行 1 ms 拍，进入 :c:func:`mote_wait` 时才将硬件重载值拉长到多个整毫秒以减少唤醒次数。由于外设中断随时可能提前唤醒 CPU 并触发重装，未满 1 ms 的周期余数必须提取到 ``m->clock.fraction`` 中保存，已结算进度记录在 ``m->clock.position``，当前硬件段长度记录在 ``m->clock.span``。

:c:func:`mote_sync` 双读跨界算法与数值算例
--------------------------------------------------------------

在 Tickless 模式下，硬件的回绕标志位（如 Cortex-M 的 ``COUNTFLAG`` 或 CH32V 的 ``SysTick->SR``）与当前计数值（``SYSTICK_VAL`` 或 ``SysTick->CNT``）分属两个寄存器，无法通过单条指令原子读取。
如果先读回绕标志得到 ``false``，紧接着硬件在下一周期发生回绕，再读计数值就会得到回绕后的新值。
若直接用这个新位置减去旧的 ``m->clock.position``，差值会出现下溢或漏算整整一个 ``span``。

``moteos/port/mote_port.c`` 用双读跨界检测消除这一竞态窗口。

.. code-block:: c

   wrapped = timer_wrap();
   pos = timer_position(span);
   if (timer_wrap()) {
       wrapped = true;
       pos = timer_position(span);
   }
   elapsed = pos - m->clock.position;
   if (wrapped) {
       elapsed += span;
   }
   m->clock.position = pos;
   elapsed += m->clock.fraction;
   m->now += elapsed / CYCLES;
   m->clock.fraction = elapsed % CYCLES;

只要两次采样之间的时间间隔不超过当前段长（即每个服务窗口至多发生一次硬件回绕），这段代码的三种执行分支都能给出一致快照。

1. 两次 ``timer_wrap()`` 均为 ``false``。读取 ``pos`` 前后均未跨界，``(wrapped=false, pos)`` 精确对应当前段内进度。
2. 第一次 ``timer_wrap()`` 为 ``true``、第二次为 ``false``。跨界发生在采样开始之前，``pos`` 已经属于新段，``(wrapped=true, pos)`` 一致有效。
3. 第二次 ``timer_wrap()`` 为 ``true``。说明跨界恰好发生在两次读取之间，首次读得的 ``pos`` 可能取自跨界前。内核丢弃旧 ``pos``，强制置位 ``wrapped = true`` 并重新读取 ``pos``，拿到跨界后的合法位置。

随后，``elapsed = pos - m->clock.position`` 与 ``if (wrapped) elapsed += span`` 利用无符号 32 位模算术统一处理了 ``pos < position`` 的情况。
即使 ``pos - m->clock.position`` 发生无符号借位，加上 ``span`` 后结果恰好等于 ``(span - m->clock.position) + pos``，即旧段剩余周期加上新段已走周期。
最后并入 ``m->clock.fraction``，用 32 位商余更新 ``m->now`` 和新的 ``m->clock.fraction``。

以下三个数值算例取自核心时钟模型规格，设每毫秒 ``CYCLES = 1000`` 周期。

.. list-table:: Tickless 记账数值追踪（``CYCLES = 1000`` 周期每毫秒）
   :header-rows: 1
   :widths: 22 28 24 26

   * - 场景步骤
     - 硬件读数与输入状态
     - 算术过程
     - 结算后状态
   * - 1. 段内首次读时
     - ``span=1000``，原 ``now=0, pos=0, frac=0``；读得 ``wrapped=0, pos=600``
     - ``elapsed = 600 - 0 + 0 = 600``
     - ``now=0, pos=600, frac=600``
   * - 2. 同位置重复采样
     - 计数器未动，读得 ``wrapped=0, pos=600``
     - ``elapsed = (600 - 600) + 600 = 600``
     - ``now=0, pos=600, frac=600``，幂等无重计
   * - 3. 再推进 650 周期
     - 跨过 1000 边界到 250，读得 ``wrapped=1, pos=250``
     - ``elapsed = (250 - 600 + 1000) + 600 = 1250``
     - ``now=1, pos=250, frac=250``
   * - 4. 10 ms 长拍早醒
     - ``span=10000, now=0, pos=0, frac=0``；3.25 ms 时早醒，``wrapped=0, pos=3250``
     - ``elapsed = 3250``，推进 3 ms 余 250；恢复 1 ms 拍
     - ``now=3, frac=250``；距原 10 ms 截止尚余 ``7*1000 - 250 = 6750`` 周期
   * - 5. 迟到的旧 SysTick 中断
     - 10 ms 到期已由前台入账，随后旧向量进入；计数未动，``wrapped=0, pos=position``
     - ``elapsed = 0 + frac``，结果小于 ``CYCLES``
     - ``now`` 增量为 0，``frac`` 保持不变

算例 5 解释了为什么不能按中断进入次数直接给 ``m->now`` 累加。
如果前台采样已经消费了回绕标志，迟到的旧 ``SysTick_Handler`` 再次进入 :c:func:`mote_sync` 时只会结算尚未入账的微小增量（计数未动时增量为 0），天然免疫重复记账。

安全分段上限、最短余拍与盲区误差
--------------------------------

Tickless 睡眠一次不能装入任意大的周期数，必须同时满足 32 位算术不溢出和硬件计数器位宽两重约束。
``moteos/port/mote_port.c`` 在编译期计算出安全整毫秒上限 ``CAP``。

.. code-block:: c

   #define SAFE_LIMIT ((UINT32_MAX - CYCLES) / 2u)
   #define LIMIT (MOTE_MAX_CYCLES < SAFE_LIMIT ? MOTE_MAX_CYCLES : SAFE_LIMIT)
   #define CAP (LIMIT / CYCLES)

``SAFE_LIMIT`` 的推导直接来自 :c:func:`mote_sync` 的最坏加法上界。
假设某次采样跨过了一次边界，``pos`` 接近 ``span`` 而旧 ``position`` 接近 0，此时本次增量 ``(pos - position) + span`` 最高可达 ``2 * span``，再加上最大为 ``CYCLES - 1`` 的旧余数 ``fraction``，总计 ``2 * span + CYCLES - 1``。
令其不超过 ``UINT32_MAX``，即得 ``span <= (UINT32_MAX - CYCLES) / 2``。

取 ``SAFE_LIMIT`` 与硬件最大单段周期数 :c:macro:`MOTE_MAX_CYCLES` 的较小值作为 ``LIMIT``，除以 ``CYCLES`` 向下取整便得到单段最大睡眠毫秒数 ``CAP``。
以 48 MHz 主频的 Cortex-M 单片机为例，SysTick 重载寄存器为 24 位，:c:macro:`MOTE_MAX_CYCLES` 为 ``16777216``，即 ``2^24``，``CYCLES = 48000``。
此时 ``SAFE_LIMIT = (4294967295 - 48000) / 2 = 2147459647``，硬件位宽更小，故 ``LIMIT = 16777216``，``CAP = 16777216 / 48000 = 349`` ms。
如果最近的定时槽在 350 ms 后到期，:c:func:`mote_wait` 将长睡切分为第一段 349 ms，醒来同步后再进入第二段 1 ms。
即使当前没有任何活动定时槽（``remaining == 0x80000000``），:c:func:`mote_wait` 也会按 ``CAP`` 分段维护时基，绝不关闭系统中唯一的可观测硬件时钟。

进入长睡前的具体装表由 ``arm_sleep()`` 完成。

1. 在持锁状态下先执行 ``timer_stop()``，再调用 :c:func:`mote_sync` 把停表前最后一段进度入账。
2. 如果同步后 ``m->now != before``，说明进入睡眠前的瞬间恰好跨过了整毫秒，可能有定时槽刚刚到期。此时立即调用 ``arm(m, CYCLES)`` 恢复 1 ms 拍并返回 ``false``，退回前台重新扫描，不进入等待。
3. 否则计算精确待装周期 ``cycles = ms * CYCLES - m->clock.fraction``，把之前累积的亚毫秒余数扣除，让硬件闹钟对齐到整毫秒网格。
4. 若 ``cycles < MOTE_MIN_CYCLES``，说明剩余时间过短，重装完成后硬件可能已经过期或低于板级最短服务间隔。此时同样恢复 1 ms 拍并放弃本次长睡。默认值 ``MOTE_MIN_CYCLES = 2`` 仅满足寄存器编码下限，量产板卡应按实测的最坏停表与中断延迟调高。

唤醒后（无论是正常到期、外部中断早醒还是伪唤醒），:c:func:`mote_wait` 统一执行停表、:c:func:`mote_sync` 对账，再调用 ``arm(m, CYCLES)`` 恢复 1 ms 固定拍。
已产生的亚毫秒余数留在 ``m->clock.fraction`` 中，留待下次进入长睡时再做扣减。

停表到重启之间计数器处于暂停状态，且没有独立连续计数器补偿。
如果单次切段（从 ``timer_stop()`` 到 ``timer_start()``）的盲区上界为 ``G`` 个 CPU 周期，经历 ``N`` 次切段后，累计漏计周期的严格上界为 ``N * G``，另加采样与硬件起拍的量化误差。
一次完整的长拍睡眠包含入睡切段与唤醒恢复两次切段。
硬件回绕标志只有 1 位，无法分辨绕回 1 次与绕回 2 次。
若最长关中断区间或嵌套中断链超过了当前计数段长度，漏掉的整拍将无法恢复。
需要在板级实测临界区长度、最长 ISR 链和唤醒漂移的方法，参见 :doc:`/guides/lowpower_tickless`。

Cortex-M 与 CH32V003 硬件端口机制对比
--------------------------------------------------------

``moteos/port/mote_port.c`` 将所有架构差异收敛到八个内联辅助函数（``irq_save``、``irq_restore``、``timer_stop``、``timer_clear``、``timer_start``、``timer_wrap``、``timer_position`` 与 ``timer_wait``），分别由 ``moteos/port/cortex.h`` 和 ``moteos/port/ch32v/mote_port.h`` 实现，前者供 ``cm0plus`` 与 ``cm3`` 共用。

.. list-table:: Cortex-M 与 CH32V003 端口原语差异
   :header-rows: 1
   :widths: 18 41 41

   * - 机制维度
     - Cortex-M（``moteos/port/cortex.h``）
     - CH32V003（``moteos/port/ch32v/mote_port.h``）
   * - 计数方向与位宽
     - 24 位向下计数，``SYSTICK_LOAD = cycles - 1``，:c:macro:`MOTE_MAX_CYCLES` 为 ``16777216u``。位置通过 ``val ? span - val : 0`` 换算，显式处理写 ``SYSTICK_VAL = 0`` 后的初始零窗口。
     - 32 位向上计数（基于 ``ch32v00x.h``），``SysTick->CNT = 0``，``SysTick->CMP = cycles - 1``，``SysTick->CTLR = 15`` 启动，:c:macro:`MOTE_MAX_CYCLES` 为 ``UINT32_MAX``。位置直接读取 ``(uint32_t)SysTick->CNT``。
   * - 回绕标志与停表
     - ``SYSTICK_CTRL`` 的 bit 16（``COUNTFLAG``）读清。``timer_stop()`` 写 ``SYSTICK_CTRL = 4`` 保留时钟源选择且不消费 ``COUNTFLAG``，确保停表后仍可采样。清挂起写 ``SCB_ICSR = 1u << 25``。
     - ``SysTick->SR`` 的 bit 0 为匹配标志，``timer_wrap()`` 见 1 后显式写 0 清除。``timer_stop()`` 写 ``SysTick->CTLR = 0``。``timer_clear()`` 同时清 ``SysTick->SR = 0`` 与 ``NVIC_ClearPendingIRQ(SysTick_IRQn)``。
   * - 临界区锁极性
     - ``PRIMASK`` 为 0 表示开中断，与 HAL 契约一致。``irq_save()`` 直接读 ``PRIMASK`` 并执行 ``cpsid i``，``irq_restore()`` 直接写回。
     - ``mstatus`` 中的 ``MIE`` 位（``0x08``，当前中断使能）为 1 表示开中断，与契约反极性；``MPIE`` 位（``0x80``）保存陷入前的中断使能状态。``irq_save()`` 用 ``csrrc`` 清除 ``0x88`` 并加 ``fence.i``，进入前 ``MIE`` 为 1 时编码返回 ``0u``，否则返回 ``0x08u | (old & 0x80u)``；``irq_restore()`` 据此反向恢复。
   * - 向量属性宏
     - :c:macro:`MOTE_VECTOR` 默认为空，普通 C 函数即可作为硬件中断入口。
     - :c:macro:`MOTE_VECTOR` 默认为 ``__attribute__((interrupt("machine")))``，适配青稞机器模式中断返回；使用厂商 fast 中断工具链时按启动文件覆盖该宏。
   * - 低功耗等待序列
     - 持锁（``PRIMASK = 1``）执行 ``dsb; wfi; isb``。挂起中断可直接唤醒 ``WFI`` 而不立即跳转 ISR，等唤醒后同步完时基再解锁响应。
     - 若 SDK 定义了 ``_WFE_``，先检查 ``NVIC->SCTLR`` 未置深睡位（bit 2），置位 bit 4 开启挂起转事件，调用 ``WFItoWFE()`` 与位于 ``.highcode`` 段的 ``_WFE_()``，醒来恢复 ``SCTLR``，全程保持关中断。未定义 ``_WFE_`` 时回退到 ``__WFI()`` 后立刻重调 ``irq_save()``。

CH32V003 的 ``_WFE_()`` 路径有一处关键细节。
WCH SDK 的 ``_WFE_()`` 实现在 ``.highcode`` 段中，启动代码必须把该段从 Flash 正确复制到 RAM 后才能调用。
在持锁状态下使用单次 ``_WFE_()``，避免了直接调用某些 SDK 的双 WFE 封装把刚到达的外设事件清掉。
如果进入等待前事件寄存器里残留了旧事件，CPU 最多立刻早醒一次，随后进入正常的停表对账与下轮循环，不会丢失任何中断或破坏时钟精度。
关于移植到其他 Cortex-M 或 RISC-V 芯片的操作细节，参见 :doc:`/guides/porting`。
