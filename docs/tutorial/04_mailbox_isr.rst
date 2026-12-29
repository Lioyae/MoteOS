第 4 课：用事务邮箱在中断与前台间安全传递变长数据
====================================================================================================

当中断服务例程从外设寄存器读出一段字节帧时，数据位于中断栈上的局部数组，返回后内存立即失效。此时不能用 :c:func:`mote_post` 借用栈指针，需要用事务邮箱按字节拷贝提交。

在本课中，你将定义一个 2 格、每格 16 字节的 :c:type:`mote_box_t`，绑定到独占事件 ID，并用主机模拟器 :c:var:`mote_host` 注入中断，依次验证五种场景。

1. 中断栈局部数组通过 :c:func:`mote_send` 发信，前台通过 :c:func:`mote_receive` 读取变长字节帧。
2. 接收缓冲区过小时返回 :c:enumerator:`MOTE_TOO_SMALL` 并写出所需字节数，在同一处理器内立即用更大缓冲区重试成功。
3. 同一通知内第二次调用 :c:func:`mote_receive` 返回 :c:enumerator:`MOTE_EMPTY`。
4. 对邮箱独占 ID 调用普通 :c:func:`mote_post` 被拒绝并返回 :c:enumerator:`MOTE_PARAM`。
5. 邮箱处理器未调用 :c:func:`mote_receive` 就返回，触发 :c:enumerator:`MOTE_CORRUPT` 故障锁存，最后通过静止重新初始化（:c:func:`mote_init`）恢复运行。

步骤 1 编写实验程序 tutorial_04.c
------------------------------------------------------------------

在仓库根目录创建 ``tutorial_04.c``，写入下面完整的 C99 程序。主机端口的 :c:var:`mote_host` 会在第 ``mote_host.at`` 次最外层解锁时执行一次 ``mote_host.pending`` 回调，用来在单线程下精确模拟一次异步中断抢占：

.. code-block:: c

   /* SPDX-License-Identifier: Apache-2.0 */
   #include <stdio.h>
   #include "mote_storage.h"
   #include "mote_port.h"

   enum { EVT_MAIL = 0 };

   static mote_t os;
   static uint8_t box_data[2 * 16];
   static uint8_t box_lengths[2];
   static mote_box_t rx_box = {
       box_data, box_lengths, sizeof box_data, sizeof box_lengths, 2, 16, 0, 0
   };

   static int mode;

   static const char *status_name(mote_status_t st)
   {
       switch (st) {
       case MOTE_OK: return "MOTE_OK";
       case MOTE_EMPTY: return "MOTE_EMPTY";
       case MOTE_PARAM: return "MOTE_PARAM";
       case MOTE_TOO_SMALL: return "MOTE_TOO_SMALL";
       case MOTE_CORRUPT: return "MOTE_CORRUPT";
       default: return "OTHER";
       }
   }

   static void isr_send_hello(mote_t *m)
   {
       uint8_t frame[] = { 'h', 'e', 'l', 'l', 'o' };
       mote_status_t st = mote_send(m, EVT_MAIL, frame, sizeof frame);
       printf("[ISR] mote_send(5B) = %s\n", status_name(st));
   }

   static void isr_send_long(mote_t *m)
   {
       uint8_t frame[] = { 'm', 'o', 't', 'e', 'o', 's', '-', 'v', '2' };
       mote_status_t st = mote_send(m, EVT_MAIL, frame, sizeof frame);
       printf("[ISR] mote_send(9B) = %s\n", status_name(st));
   }

   static void on_mail(mote_t *m, uint16_t id, void *arg, void *ctx)
   {
       uint8_t small_buf[4];
       uint8_t full_buf[16];
       uint8_t len = 0;
       mote_status_t st;
       (void)arg;
       (void)ctx;

       if (mode == 0) {
           st = mote_receive(m, id, full_buf, sizeof full_buf, &len);
           printf("[FG] normal receive = %s len=%u data=%.*s\n",
                  status_name(st), (unsigned)len, (int)len, (const char *)full_buf);
       } else if (mode == 1) {
           st = mote_receive(m, id, small_buf, sizeof small_buf, &len);
           printf("[FG] 4B buffer receive = %s required=%u\n",
                  status_name(st), (unsigned)len);
           st = mote_receive(m, id, full_buf, sizeof full_buf, &len);
           printf("[FG] retry 16B buffer = %s len=%u data=%.*s\n",
                  status_name(st), (unsigned)len, (int)len, (const char *)full_buf);
           st = mote_receive(m, id, full_buf, sizeof full_buf, &len);
           printf("[FG] second receive = %s\n", status_name(st));
       } else {
           printf("[FG] returning without mote_receive\n");
       }
   }

   static const mote_entry_t events[] = {
       { on_mail, NULL, &rx_box }
   };

   static void trigger_isr(mote_t *m, void (*isr)(mote_t *))
   {
       uint32_t now = 0;
       mote_host.pending = isr;
       mote_host.at = mote_host.unlocks + 1;
       (void)mote_now(m, &now);
   }

   int main(void)
   {
       uint8_t dummy = 0xAA;
       mote_status_t st;

       if (mote_init(&os, events, 1, 0) != MOTE_OK) {
           return 1;
       }

       printf("[1] normal variable-length ISR send and foreground receive\n");
       mode = 0;
       trigger_isr(&os, isr_send_hello);
       (void)mote_poll(&os);

       printf("[2] MOTE_TOO_SMALL retry and second read MOTE_EMPTY\n");
       mode = 1;
       trigger_isr(&os, isr_send_long);
       (void)mote_poll(&os);

       printf("[3] mote_post rejected on mailbox ID\n");
       st = mote_post(&os, EVT_MAIL, NULL);
       printf("mote_post(EVT_MAIL) = %s\n", status_name(st));

       printf("[4] missing mote_receive latches MOTE_CORRUPT, then recover\n");
       mode = 2;
       trigger_isr(&os, isr_send_hello);
       st = mote_poll(&os);
       printf("mote_poll after skipped receive = %s\n", status_name(st));
       st = mote_send(&os, EVT_MAIL, &dummy, 1);
       printf("mote_send while fault latched = %s\n", status_name(st));
       st = mote_poll(&os);
       printf("mote_poll while fault latched = %s\n", status_name(st));

       /* Quiescent recovery: stop all producers, then call mote_init */
       st = mote_init(&os, events, 1, 0);
       printf("quiescent mote_init = %s\n", status_name(st));
       mode = 0;
       trigger_isr(&os, isr_send_hello);
       st = mote_poll(&os);
       printf("mote_poll after recovery = %s\n", status_name(st));
       return 0;
   }

步骤 2 编译并运行
------------------------------------

默认配置下 :c:macro:`MOTE_MAIL` 为 1、:c:macro:`MOTE_ASSERT` 为 0，可直接编译运行（Linux 或 macOS 去掉 ``.exe`` 后缀）：

.. code-block:: bash

   $ gcc -std=c99 -Wall -Wextra -Werror -pedantic -Wvla \
       -Imoteos/include -Imoteos/port -Imoteos/port/host \
       tutorial_04.c moteos/src/mote.c moteos/port/host/host.c \
       -o tutorial_04.exe
   $ ./tutorial_04.exe

核对终端输出：

.. code-block:: text

   [1] normal variable-length ISR send and foreground receive
   [ISR] mote_send(5B) = MOTE_OK
   [FG] normal receive = MOTE_OK len=5 data=hello
   [2] MOTE_TOO_SMALL retry and second read MOTE_EMPTY
   [ISR] mote_send(9B) = MOTE_OK
   [FG] 4B buffer receive = MOTE_TOO_SMALL required=9
   [FG] retry 16B buffer = MOTE_OK len=9 data=moteos-v2
   [FG] second receive = MOTE_EMPTY
   [3] mote_post rejected on mailbox ID
   mote_post(EVT_MAIL) = MOTE_PARAM
   [4] missing mote_receive latches MOTE_CORRUPT, then recover
   [ISR] mote_send(5B) = MOTE_OK
   [FG] returning without mote_receive
   mote_poll after skipped receive = MOTE_CORRUPT
   mote_send while fault latched = MOTE_CORRUPT
   mote_poll while fault latched = MOTE_CORRUPT
   quiescent mote_init = MOTE_OK
   [ISR] mote_send(5B) = MOTE_OK
   [FG] normal receive = MOTE_OK len=5 data=hello
   mote_poll after recovery = MOTE_OK

步骤 3 对照输出理解邮箱契约
------------------------------------------------------------

**描述符字段与表项绑定。** :c:type:`mote_box_t` 的 8 个成员依次是数据缓冲区 ``data``、长度数组 ``lengths``、数据区字节容量 ``bytes``、长度数组元素个数 ``entries``、格数 ``depth``、单格最大字节数 ``width`` 以及两个内部游标 ``head`` 和 ``count``。初始化时 :c:func:`mote_init` 会校验 ``depth`` 和 ``width`` 都在 ``1..255`` 范围内，``entries >= depth``，``bytes >= depth * width``，并且同一个邮箱只能绑定到一个事件项。事件表直接写 ``{ on_mail, NULL, &rx_box }``，不再使用 :c:macro:`MOTE_ENTRY`。

**中断按值提交与单次事务读取。** 第 1 段中，``isr_send_hello`` 在函数返回前就把 5 字节 ``hello`` 拷贝进 ``box_data`` 并原子提交一个事件项，随后栈上的 ``frame`` 即可安全销毁。第 2 段展示了单次通知的事务规则。

- 当接收目标 ``small_buf`` 只有 4 字节而信件有 9 字节时，:c:func:`mote_receive` 返回 :c:enumerator:`MOTE_TOO_SMALL`，同时把实际所需长度 ``9`` 写进 ``len``，并且不弹出信件。
- 紧接着用 16 字节 ``full_buf`` 重试，成功取出 ``moteos-v2`` 并结束本次收件事务。
- 事务结束后再次调用 :c:func:`mote_receive`，收到 :c:enumerator:`MOTE_EMPTY`。在非匹配邮箱处理器之外的前台调用 :c:func:`mote_receive` 同样返回 :c:enumerator:`MOTE_EMPTY`。中断服务例程禁止调用 :c:func:`mote_receive`。

**通知 ID 独占性。** 第 3 段验证，绑定了邮箱的事件 ID 只接受 :c:func:`mote_send`，对其调用 :c:func:`mote_post`、:c:func:`mote_replace`、:c:func:`mote_once` 或 :c:func:`mote_every` 都会返回 :c:enumerator:`MOTE_PARAM`。

**漏收锁存与静止恢复。** 邮箱通知队列与邮箱格子保持一一对应。第 4 段中，``on_mail`` 没有调用 :c:func:`mote_receive` 就返回，内核立即将实例标记为故障锁存并让 :c:func:`mote_poll` 返回 :c:enumerator:`MOTE_CORRUPT` （如果编译时开启了 ``-DMOTE_ASSERT=1``，主机端会在同一位置触发 :c:func:`mote_assert_fail` 并中止进程）。锁存之后，后续的 :c:func:`mote_send` 和 :c:func:`mote_poll` 均持续返回 :c:enumerator:`MOTE_CORRUPT`。恢复的唯一合法步骤是先停掉所有中断与硬件时钟源，确保实例完全静止，再调用 :c:func:`mote_init` 重置实例和邮箱游标，随后系统恢复正常收发。

下一课
------

前四课覆盖了内核全部主机侧能力。在 :doc:`/tutorial/05_first_mcu_project` 中，你将把完全相同的事件表、定时槽和事务邮箱部署到 STM32 与 CH32V003 单片机工程中。
