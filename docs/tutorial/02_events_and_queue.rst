第 2 课：事件投递、最新值覆盖与满队丢弃观察
========================================================================================

在本课中，你将把事件队列容量编译为 3 格（``-DMOTE_QUEUE=3``），编写一个完整的主机程序，亲手验证四件事。

1. :c:func:`mote_replace` 从队尾向队头扫描并覆盖同 ID 事件的规则（``A1, B, A2`` 变为 ``A1, B, A3``）。
2. 队列满时 :c:func:`mote_post` 返回 :c:enumerator:`MOTE_FULL`，以及 :c:func:`mote_hook` 如何在弹出事件之前以无锁方式批量报告丢弃。
3. 在处理器和钩子内部重入调用 :c:func:`mote_poll` 或 :c:func:`mote_hook` 时收到 :c:enumerator:`MOTE_BUSY`。
4. 重新注册或解除钩子会清空待报批次，同时保留 :c:func:`mote_drops` 的累计总数。

步骤 1 编写实验程序 tutorial_02.c
------------------------------------------------------------------

在仓库根目录创建 ``tutorial_02.c``，写入下面完整的 C99 程序：

.. code-block:: c

   /* SPDX-License-Identifier: Apache-2.0 */
   #include <stdio.h>
   #include "mote_storage.h"
   #include "mote_port.h"

   enum { EVT_A = 0, EVT_B = 1 };

   static mote_t os;
   static int a1 = 1, a2 = 2, a3 = 3, b_val = 10;
   static int hook_repost_val = 99;
   static int trigger_repost;

   static const char *status_name(mote_status_t st)
   {
       switch (st) {
       case MOTE_OK: return "MOTE_OK";
       case MOTE_EMPTY: return "MOTE_EMPTY";
       case MOTE_BUSY: return "MOTE_BUSY";
       case MOTE_FULL: return "MOTE_FULL";
       default: return "OTHER";
       }
   }

   static void on_a(mote_t *m, uint16_t id, void *arg, void *ctx)
   {
       int *v = (int *)arg;
       mote_status_t nested = mote_poll(m);
       (void)ctx;
       printf("handler A id=%u arg=%d (nested mote_poll=%s)\n",
              (unsigned)id, v ? *v : -1, status_name(nested));
   }

   static void on_b(mote_t *m, uint16_t id, void *arg, void *ctx)
   {
       int *v = (int *)arg;
       (void)m;
       (void)ctx;
       printf("handler B id=%u arg=%d\n", (unsigned)id, v ? *v : -1);
   }

   static void on_drop(mote_t *m, uint32_t total, uint32_t batch, uint16_t last, void *ctx)
   {
       const char *tag = (const char *)ctx;
       mote_status_t nested = mote_hook(m, NULL, NULL);
       printf("hook[%s] total=%lu batch=%lu last_id=%u (nested mote_hook=%s)\n",
              tag, (unsigned long)total, (unsigned long)batch,
              (unsigned)last, status_name(nested));
       if (trigger_repost) {
           mote_status_t st = mote_post(m, EVT_A, &hook_repost_val);
           trigger_repost = 0;
           printf("hook repost while queue full = %s\n", status_name(st));
       }
   }

   static const mote_entry_t events[] = {
       MOTE_ENTRY(on_a, NULL),
       MOTE_ENTRY(on_b, NULL)
   };

   int main(void)
   {
       uint32_t drops = 0;
       mote_status_t st;

       if (mote_init(&os, events, 2, 0) != MOTE_OK) {
           return 1;
       }

       printf("[1] replace tail-to-head (A1, B, A2 -> A1, B, A3)\n");
       (void)mote_post(&os, EVT_A, &a1);
       (void)mote_post(&os, EVT_B, &b_val);
       (void)mote_post(&os, EVT_A, &a2);
       st = mote_replace(&os, EVT_A, &a3);
       printf("mote_replace(A, a3) = %s\n", status_name(st));

       while ((st = mote_poll(&os)) == MOTE_OK) {
       }
       printf("after drain = %s\n", status_name(st));

       printf("[2] full queue drops and batch hook\n");
       (void)mote_hook(&os, on_drop, "obs1");
       (void)mote_post(&os, EVT_A, &a1);
       (void)mote_post(&os, EVT_B, &b_val);
       (void)mote_post(&os, EVT_A, &a2);
       st = mote_post(&os, EVT_B, &b_val);
       printf("4th post (B) = %s\n", status_name(st));
       st = mote_post(&os, EVT_A, &a3);
       printf("5th post (A) = %s\n", status_name(st));

       trigger_repost = 1;
       (void)mote_poll(&os);
       (void)mote_poll(&os);
       while (mote_poll(&os) == MOTE_OK) {
       }

       printf("[3] re-registering hook clears pending batch and keeps total\n");
       (void)mote_post(&os, EVT_A, &a1);
       (void)mote_post(&os, EVT_A, &a2);
       (void)mote_post(&os, EVT_A, &a3);
       (void)mote_post(&os, EVT_B, &b_val);
       (void)mote_hook(&os, on_drop, "obs2");
       while (mote_poll(&os) == MOTE_OK) {
       }
       (void)mote_drops(&os, &drops);
       printf("final mote_drops = %lu\n", (unsigned long)drops);
       return 0;
   }

步骤 2 以 MOTE_QUEUE=3 编译并运行
--------------------------------------------------------------------

将所有源文件统一带上 ``-DMOTE_QUEUE=3`` 编译。因为 :c:macro:`MOTE_QUEUE` 决定 ``struct mote`` 中环形队列数组的尺寸，所以应用程序和 ``moteos/src/mote.c`` 必须使用相同的宏值。在 Linux 或 macOS 上去掉输出文件名中的 ``.exe`` 后缀：

.. code-block:: bash

   $ gcc -std=c99 -Wall -Wextra -Werror -pedantic -Wvla \
       -DMOTE_QUEUE=3 -Imoteos/include -Imoteos/port -Imoteos/port/host \
       tutorial_02.c moteos/src/mote.c moteos/port/host/host.c \
       -o tutorial_02.exe
   $ ./tutorial_02.exe

核对终端输出，结果应与下面逐行一致：

.. code-block:: text

   [1] replace tail-to-head (A1, B, A2 -> A1, B, A3)
   mote_replace(A, a3) = MOTE_OK
   handler A id=0 arg=1 (nested mote_poll=MOTE_BUSY)
   handler B id=1 arg=10
   handler A id=0 arg=3 (nested mote_poll=MOTE_BUSY)
   after drain = MOTE_EMPTY
   [2] full queue drops and batch hook
   4th post (B) = MOTE_FULL
   5th post (A) = MOTE_FULL
   hook[obs1] total=2 batch=2 last_id=0 (nested mote_hook=MOTE_BUSY)
   hook repost while queue full = MOTE_FULL
   handler A id=0 arg=1 (nested mote_poll=MOTE_BUSY)
   hook[obs1] total=3 batch=1 last_id=0 (nested mote_hook=MOTE_BUSY)
   handler B id=1 arg=10
   handler A id=0 arg=2 (nested mote_poll=MOTE_BUSY)
   [3] re-registering hook clears pending batch and keeps total
   handler A id=0 arg=1 (nested mote_poll=MOTE_BUSY)
   handler A id=0 arg=2 (nested mote_poll=MOTE_BUSY)
   handler A id=0 arg=3 (nested mote_poll=MOTE_BUSY)
   final mote_drops = 4

步骤 3 对照输出理解四条规则
------------------------------------------------------------

**队尾优先覆盖规则。** 第 1 段先向 3 格队列依次投递 ``A1``、``B``、``A2``，此时队列已满。调用 :c:func:`mote_replace` 投递 ``A3`` 时，内核从队尾向队头扫描，命中最后一个同 ID 项 ``A2``，仅替换其 ``arg`` 指针而不占用新格子，因此返回 :c:enumerator:`MOTE_OK`。随后的消费顺序仍然是 ``A(1)``、``B(10)``、``A(3)``，没有破坏队头旧项和 ``B`` 的相对位置。

**指针借用生命周期。** 普通事件的 ``arg`` 仅存储一个 ``void *`` 指针（允许 ``NULL``），内核不拷贝指向的内容。本例把 ``a1``、``a2``、``a3``、``b_val`` 定义为文件作用域 ``static`` 变量，避免函数返回后指针悬空。在真实工程中，应用必须确保对象一直存活到所有定时槽、在队事件以及正在运行的处理器都释放该引用为止。即使调用 :c:func:`mote_replace` 覆盖了队列尾部参数，也不代表队头或正在执行的处理器已经用完旧指针。

**轮询返回码与重入保护。** 每一次调用 :c:func:`mote_poll` 会根据本轮是否完成工作返回对应状态码。

- :c:enumerator:`MOTE_OK` 表示本轮至少完成了一项工作，包括定时槽入队、触发丢弃钩子或执行一个事件处理器。
- :c:enumerator:`MOTE_EMPTY` 表示定时槽无到期、无待报丢弃批次且队列为空，如第 1 段末尾的 ``after drain = MOTE_EMPTY``。
- :c:enumerator:`MOTE_BUSY` 表示内核当前处于驱动中（``driving == 1``）或调用入口已屏蔽中断。第 1 段和第 2 段的输出证明，在事件处理器内部重入 :c:func:`mote_poll`，以及在丢弃钩子内部调用 :c:func:`mote_hook`，都会立即返回 :c:enumerator:`MOTE_BUSY`。

**批量丢弃钩子的执行时机与清空语义。** 观察第 2 段和第 3 段的输出，可以确认三个关键行为。

- 连续两次满队失败（第 4 次投递 ``B`` 和第 5 次投递 ``A``）被合并为一次钩子调用 ``total=2 batch=2 last_id=0``，``last_id`` 记录该批次最后一次失败的事件 ID。
- 在一轮 :c:func:`mote_poll` 中，内核先锁内取走并清零待报批次，解锁执行 :c:type:`mote_hook_t` 回调，钩子返回后才锁内弹出一个队头事件。因此在钩子执行瞬间，3 格队列仍然满载，钩子内部调用 ``mote_post`` 会返回 :c:enumerator:`MOTE_FULL`，并将 ``total=3 batch=1`` 留到下一轮 :c:func:`mote_poll` 报告。
- 第 3 段先制造第 4 次丢弃，再于轮询前重新调用 :c:func:`mote_hook` （改为 ``obs2`` ）。重新注册钩子或传 ``NULL`` 解除钩子都会清零待报批次标志，所以 ``obs2`` 没有触发，但 :c:func:`mote_drops` 读取到的累计值 ``final mote_drops = 4`` 仍然完整保留。

下一课
------

你已经掌握了普通事件 FIFO、最新值替换与满队观察。在 :doc:`/tutorial/03_timers_and_slots` 中，你将把队列收紧到 2 格，观察定时槽在满队时的三种处置策略、周期相位算法与 32 位时间戳回绕。
