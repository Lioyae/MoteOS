第 3 课：单次延时、周期相位与满队策略
================================================================================

在本课中，你将编写一个基于 ``MOTE_QUEUE=2`` 的主机程序，依次验证三组定时槽行为。

1. 队列满载时，:c:enumerator:`MOTE_RETRY`、:c:enumerator:`MOTE_DROP` 和 :c:enumerator:`MOTE_LATEST` 三种策略在丢弃计数和槽位生命周期上的差异。
2. 周期定时槽（:c:func:`mote_every`）在严重逾期后如何回到原始相位线，以及 :c:func:`mote_cancel`、:c:func:`mote_restart` 和 :c:func:`mote_stop` 的边界返回码。
3. 将初始时钟设为 ``0xFFFFFFF0u``，验证单次计划跨过 ``0xFFFFFFFF`` 边界回绕到 0 之后仍能按准确毫秒时刻触发。

步骤 1 编写实验程序 tutorial_03.c
------------------------------------------------------------------

在仓库根目录创建 ``tutorial_03.c``，写入下面完整的 C99 程序：

.. code-block:: c

   /* SPDX-License-Identifier: Apache-2.0 */
   #include <stdio.h>
   #include "mote_storage.h"
   #include "mote_port.h"

   enum { EVT_A = 0, EVT_B = 1, EVT_P = 2 };

   static mote_t os;
   static int v1 = 1, v2 = 2, v99 = 99;

   static const char *status_name(mote_status_t st)
   {
       switch (st) {
       case MOTE_OK: return "MOTE_OK";
       case MOTE_EMPTY: return "MOTE_EMPTY";
       case MOTE_NOT_FOUND: return "MOTE_NOT_FOUND";
       case MOTE_BUSY: return "MOTE_BUSY";
       case MOTE_FULL: return "MOTE_FULL";
       default: return "OTHER";
       }
   }

   static void log_event(mote_t *m, uint16_t id, void *arg, void *ctx)
   {
       uint32_t now = 0;
       int *v = (int *)arg;
       const char *name = (const char *)ctx;
       (void)mote_now(m, &now);
       printf("  [%lu ms] %s id=%u arg=%d\n",
              (unsigned long)now, name, (unsigned)id, v ? *v : 0);
   }

   static const mote_entry_t events[] = {
       MOTE_ENTRY(log_event, "EVT_A"),
       MOTE_ENTRY(log_event, "EVT_B"),
       MOTE_ENTRY(log_event, "EVT_P")
   };

   static void drain(mote_t *m)
   {
       while (mote_poll(m) == MOTE_OK) {
       }
   }

   int main(void)
   {
       mote_due_t due;
       uint32_t drops = 0;

       printf("[1] full-queue policies (MOTE_QUEUE=2)\n");
       (void)mote_init(&os, events, 3, 0);

       /* 1a. MOTE_RETRY: reschedules to now + 1 without counting a drop */
       (void)mote_post(&os, EVT_A, &v1);
       (void)mote_post(&os, EVT_B, &v2);
       (void)mote_once(&os, 0, EVT_A, &v99, 5, MOTE_RETRY);
       mote_advance(&os, 5);
       (void)mote_poll(&os);
       (void)mote_drops(&os, &drops);
       (void)mote_next(&os, &due);
       printf("RETRY on full queue: drops=%lu next=(valid=%d ms=%lu)\n",
              (unsigned long)drops, due.valid ? 1 : 0, (unsigned long)due.ms);
       mote_advance(&os, 1);
       drain(&os);

       /* 1b. MOTE_DROP: releases slot and increments drop count */
       (void)mote_post(&os, EVT_A, &v1);
       (void)mote_post(&os, EVT_B, &v2);
       (void)mote_once(&os, 0, EVT_A, &v99, 5, MOTE_DROP);
       mote_advance(&os, 5);
       (void)mote_poll(&os);
       (void)mote_drops(&os, &drops);
       (void)mote_next(&os, &due);
       printf("DROP on full queue: drops=%lu next=(valid=%d ms=%lu)\n",
              (unsigned long)drops, due.valid ? 1 : 0, (unsigned long)due.ms);
       drain(&os);

       /* 1c. MOTE_LATEST: updates matching tail entry; drops if no match */
       (void)mote_post(&os, EVT_A, &v1);
       (void)mote_post(&os, EVT_B, &v2);
       (void)mote_once(&os, 0, EVT_A, &v99, 5, MOTE_LATEST);
       (void)mote_once(&os, 1, EVT_P, &v99, 5, MOTE_LATEST);
       mote_advance(&os, 5);
       drain(&os);
       (void)mote_drops(&os, &drops);
       printf("LATEST (1 hit and 1 miss): drops=%lu\n", (unsigned long)drops);

       printf("[2] periodic phase, cancel, stop, and restart\n");
       (void)mote_init(&os, events, 3, 0);
       (void)mote_every(&os, 0, EVT_P, &v1, 10, MOTE_DROP);
       mote_advance(&os, 23);
       (void)mote_poll(&os);
       (void)mote_next(&os, &due);
       printf("serviced at 23 ms, next due in %lu ms (target 30 ms)\n",
              (unsigned long)due.ms);
       printf("mote_cancel on periodic slot = %s\n",
              status_name(mote_cancel(&os, 0)));
       (void)mote_restart(&os, 0, 15);
       (void)mote_next(&os, &due);
       printf("after mote_restart(15) at 23 ms, next due in %lu ms\n",
              (unsigned long)due.ms);
       printf("mote_stop on periodic slot = %s\n",
              status_name(mote_stop(&os, 0)));
       printf("mote_stop on empty slot = %s\n",
              status_name(mote_stop(&os, 0)));

       printf("[3] uint32_t wraparound across 0xFFFFFFFF\n");
       (void)mote_init(&os, events, 3, 0xFFFFFFF0u);
       (void)mote_once(&os, 0, EVT_A, &v1, 15, MOTE_DROP);
       (void)mote_once(&os, 1, EVT_B, &v2, 30, MOTE_DROP);
       mote_advance(&os, 15);
       drain(&os);
       mote_advance(&os, 15);
       drain(&os);
       return 0;
   }

步骤 2 以 MOTE_QUEUE=2 编译并运行
--------------------------------------------------------------------

执行下面命令编译并运行程序（Linux 或 macOS 去掉 ``.exe`` 后缀）：

.. code-block:: bash

   $ gcc -std=c99 -Wall -Wextra -Werror -pedantic -Wvla \
       -DMOTE_QUEUE=2 -Imoteos/include -Imoteos/port -Imoteos/port/host \
       tutorial_03.c moteos/src/mote.c moteos/port/host/host.c \
       -o tutorial_03.exe
   $ ./tutorial_03.exe

核对终端输出：

.. code-block:: text

   [1] full-queue policies (MOTE_QUEUE=2)
     [5 ms] EVT_A id=0 arg=1
   RETRY on full queue: drops=0 next=(valid=1 ms=1)
     [6 ms] EVT_B id=1 arg=2
     [6 ms] EVT_A id=0 arg=99
     [11 ms] EVT_A id=0 arg=1
   DROP on full queue: drops=1 next=(valid=0 ms=0)
     [11 ms] EVT_B id=1 arg=2
     [16 ms] EVT_A id=0 arg=99
     [16 ms] EVT_B id=1 arg=2
   LATEST (1 hit and 1 miss): drops=2
   [2] periodic phase, cancel, stop, and restart
     [23 ms] EVT_P id=2 arg=1
   serviced at 23 ms, next due in 7 ms (target 30 ms)
   mote_cancel on periodic slot = MOTE_BUSY
   after mote_restart(15) at 23 ms, next due in 15 ms
   mote_stop on periodic slot = MOTE_OK
   mote_stop on empty slot = MOTE_NOT_FOUND
   [3] uint32_t wraparound across 0xFFFFFFFF
     [4294967295 ms] EVT_A id=0 arg=1
     [14 ms] EVT_B id=1 arg=2

步骤 3 拆解三组实验结果
------------------------------------------------

**满队时的三种入队策略。** 队列容量为 2，每次到期前都先填满 ``EVT_A`` 和 ``EVT_B`` 两项，分别测试 :c:type:`mote_policy_t` 的三个枚举值。

- :c:enumerator:`MOTE_RETRY` 仅用于 :c:func:`mote_once` （传给 :c:func:`mote_every` 会返回 :c:enumerator:`MOTE_PARAM` ）。5 ms 到期时队列已满，内核没有放弃该槽，也不增加丢弃计数（``drops=0``），而是把截止时刻推到 ``now + 1``。此时 :c:func:`mote_next` 返回 ``valid=1, ms=1``。时钟再前进 1 ms 到达 6 ms 时，队列已有空位，``arg=99`` 得以投递执行。
- :c:enumerator:`MOTE_DROP` 在 11 ms 遇到满队，直接释放槽 0 并将丢弃计数加 1（``drops=1``）。此时没有活动槽位，:c:func:`mote_next` 报告 ``valid=0, ms=0``。
- :c:enumerator:`MOTE_LATEST` 在 16 ms 同时到期两个槽。槽 0 的 ``EVT_A`` 在队内命中了同 ID 项，直接将其参数从 ``1`` 替换为 ``99``，不计丢弃；槽 1 的 ``EVT_P`` 在队内无匹配且队列已满，最终释放槽位并计一次丢弃（``drops`` 从 1 增至 2）。

**周期相位保持与控制接口。** 第 2 段在 0 ms 登记了周期为 10 ms 的槽 0，首次截止为 10 ms。程序一次性推进 23 ms 才轮询，此时逾期量为 13 ms。周期计划在漏拍时只入队一次，随后按照 ``now + (period - late % period)`` 计算下一次截止，即 ``23 + (10 - 13 % 10) = 30``，因此 :c:func:`mote_next` 返回距离下一次到期还有 ``7 ms``，而不是 ``23 + 10 = 33``。

- :c:func:`mote_cancel` 只允许撤销单次计划，对活动周期槽调用会返回 :c:enumerator:`MOTE_BUSY`。这条约束让中断服务例程可以安全操作自己的单次槽，而不会误停前台的周期任务。
- :c:func:`mote_restart` 要求槽位当前处于活动状态，它从当前 ``now`` 重新加上新时长，并对周期槽同步更新周期值。本例在 23 ms 调用 ``mote_restart(&os, 0, 15)`` 后，:c:func:`mote_next` 立即变为 ``15 ms``。
- :c:func:`mote_stop` 可以停止任意活动槽位；对已停止的空槽再次调用，返回 :c:enumerator:`MOTE_NOT_FOUND`。

**32 位无符号时钟回绕。** 第 3 段用 ``mote_init(&os, events, 3, 0xFFFFFFF0u)`` 把初始时刻设在 32 位上限前 16 ms。

- 槽 0 延时 15 ms，绝对截止恰好等于 ``0xFFFFFFFF``（十进制 ``4294967295``），前进 15 ms 后准时触发 ``[4294967295 ms] EVT_A``。
- 槽 1 延时 30 ms，模 ``2^32`` 加法后的绝对截止为 ``0x0000000E``（十进制 ``14``），再前进 15 ms 后准时触发 ``[14 ms] EVT_B``。

内核使用无符号差值与半圈阈值 ``INT32_MAX`` 判断到期与否，更多时钟与 tickless 数学细节请参阅 :doc:`/explanation/time_and_tickless`。

下一课
------

普通事件通过指针借用传参，无法直接传递中断栈上的局部数组。在 :doc:`/tutorial/04_mailbox_isr` 中，你将使用事务邮箱按值拷贝变长数据，并演练收件缓冲不足和漏收故障锁存。
