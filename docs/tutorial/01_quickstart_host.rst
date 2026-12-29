第 1 课：在主机上编译并运行第一个定时点灯程序
========================================================================================

在本课中，你将在主机上配置并构建 MoteOS v2 仓库，运行全部 17 项回归测试和自带的定时点灯程序 ``blink``。随后你将逐段阅读 ``examples/host/main.c``，并动手改写程序，增加一个 250 ms 的高频事件槽。

步骤 1 配置构建并运行回归测试
--------------------------------------------------------------

在仓库根目录执行 CMake 配置命令，指定 Ninja 生成器和 GCC 编译器：

.. code-block:: bash

   $ cmake -S . -B build-v2 -G Ninja -DCMAKE_C_COMPILER=gcc

配置完成后，构建并执行 ``check`` 目标。该目标会编译所有主机配置变体和 ``blink`` 可执行文件，并自动运行 CTest 套件：

.. code-block:: bash

   $ cmake --build build-v2 --target check

全部通过后，终端末尾会报告 17 项全部通过（``100% tests passed``，不同版本 CTest 可能附带 ``0 tests failed`` 字样）。如果此前配置了 MSVC，配置阶段会直接报错 ``Use MinGW GCC or Clang``，切换到 MinGW GCC 或 Clang 后重新生成 ``build-v2``。

步骤 2 运行 blink 并核对输出
------------------------------------------------------------

直接运行刚生成的 ``blink`` 可执行文件。在 Windows（MinGW）下运行：

.. code-block:: bash

   $ ./build-v2/blink.exe

在 Linux 或 macOS 下运行：

.. code-block:: bash

   $ ./build-v2/blink

终端会打印恰好 4 行输出：

.. code-block:: text

   500 ms  LED ON
   1000 ms  LED OFF
   1500 ms  LED ON
   2000 ms  LED OFF

每一次输出对应一次 500 ms 的周期到期。接下来打开源码，看清内核如何把时间推进变成事件回调。

步骤 3 逐段阅读 examples/host/main.c
----------------------------------------------------------------------

下面是 ``examples/host/main.c`` 的完整内容：

.. literalinclude:: ../../examples/host/main.c
   :language: c
   :linenos:

按执行与声明顺序拆解其中的每一个要素。

1. **区分存储头文件与业务头文件（第 3 至 4 行）。** ``mote.h`` 只做不透明前向声明 ``typedef struct mote mote_t;`` 并暴露业务 API。需要静态分配实例变量的源文件才包含 ``mote_storage.h``，让编译器获知 ``struct mote`` 的大小。``mote_storage.h`` 内部已包含 ``mote.h``，应用代码只通过 API 操作实例，不直接读写内部字段。主机模拟器头文件 ``mote_port.h`` 声明了 :c:func:`mote_advance`。
2. **静态分配内核实例（第 6 行）。** ``static mote_t os;`` 分配一个 :c:type:`mote_t` 实例，将事件队列、定时槽表和状态字段全部放在静态存储区，不依赖堆分配。实例在活动期间地址必须保持稳定，不能复制。
3. **编写事件处理器并读取时钟（第 9 至 19 行）。** 处理器 ``toggle`` 的签名符合 :c:type:`mote_handler_t`，依次接收实例指针、事件 ID、借用参数指针和注册上下文。函数内部调用 :c:func:`mote_now` 读取当前 32 位毫秒时钟，递增 ``blinks`` 并打印 LED 状态。
4. **定义静态事件表（第 21 行）。** ``events`` 数组的元素类型为 :c:type:`mote_entry_t`，数组下标就是事件 ID，本例中 ID 0 绑定到 ``toggle``，上下文为 ``NULL``。使用 :c:macro:`MOTE_ENTRY` 可以在 :c:macro:`MOTE_MAIL` 打开或关闭时保持初始化写法一致。事件表本身由应用长期持有，地址在运行期间不能失效。
5. **初始化内核实例（第 26 行）。** 调用 :c:func:`mote_init` 传入实例地址 ``&os``、事件表 ``events``、表长 ``1`` 和初始毫秒数 ``0``。初始化成功返回 :c:enumerator:`MOTE_OK`。
6. **登记周期定时槽（第 27 行）。** 调用 :c:func:`mote_every` （``mote_every(&os, 0, 0, NULL, 500, MOTE_DROP)``）将槽 0 绑定到事件 ID 0，参数为 ``NULL``，周期为 500 ms，满队策略为 :c:enumerator:`MOTE_DROP`。
7. **推进主机时钟并单步驱动（第 30 至 35 行）。** 主机端口没有硬件定时器中断，所以循环里每轮先用 :c:func:`mote_advance` 把时钟前进 500 ms，再调用 :c:func:`mote_poll`。一次 :c:func:`mote_poll` 会先检查所有已到期定时槽并入队，然后弹出并执行最多一个事件。

关于内核执行阶段和设计背景的完整说明，请参阅 :doc:`/explanation/architecture_and_execution`。

步骤 4 动手练习，添加 250 ms 的第二个周期事件
----------------------------------------------------------------------------------------

现在扩展刚才的程序。保留 500 ms 的 ``EVT_SLOW`` （槽 0，ID 0），再增加一个 250 ms 的 ``EVT_FAST`` （槽 1，ID 1），并将时间推进步长改为 250 ms，共推进 4 步（总时长 1000 ms）。

在 500 ms 和 1000 ms 两个时刻，槽 0 和槽 1 会同时到期。一次 :c:func:`mote_poll` 会把两个到期事件都放入队列，但只弹出执行队头的第一个事件。因此每次推进时间后，需要用 ``while ((st = mote_poll(&os)) == MOTE_OK)`` 把本拍产生的事件全部消费完，直到返回 :c:enumerator:`MOTE_EMPTY`。

在仓库根目录新建 ``tutorial_01_ex.c``，写入下面完整的 C99 代码：

.. code-block:: c

   /* SPDX-License-Identifier: Apache-2.0 */
   #include <stdio.h>
   #include "mote_storage.h"
   #include "mote_port.h"

   enum { EVT_SLOW = 0, EVT_FAST = 1 };

   static mote_t os;
   static unsigned slow_count;
   static unsigned fast_count;

   static void on_slow(mote_t *m, uint16_t id, void *arg, void *ctx)
   {
       uint32_t now;
       (void)id;
       (void)arg;
       (void)ctx;
       if (mote_now(m, &now) == MOTE_OK) {
           ++slow_count;
           printf("%lu ms  LED %s\n", (unsigned long)now, slow_count & 1u ? "ON" : "OFF");
       }
   }

   static void on_fast(mote_t *m, uint16_t id, void *arg, void *ctx)
   {
       uint32_t now;
       (void)id;
       (void)arg;
       (void)ctx;
       if (mote_now(m, &now) == MOTE_OK) {
           ++fast_count;
           printf("%lu ms  TICK #%u\n", (unsigned long)now, fast_count);
       }
   }

   static const mote_entry_t events[] = {
       MOTE_ENTRY(on_slow, NULL),
       MOTE_ENTRY(on_fast, NULL)
   };

   int main(void)
   {
       unsigned i;
       if (mote_init(&os, events, 2, 0) != MOTE_OK ||
           mote_every(&os, 0, EVT_SLOW, NULL, 500, MOTE_DROP) != MOTE_OK ||
           mote_every(&os, 1, EVT_FAST, NULL, 250, MOTE_DROP) != MOTE_OK) {
           return 1;
       }
       for (i = 0; i < 4; ++i) {
           mote_status_t st;
           mote_advance(&os, 250);
           while ((st = mote_poll(&os)) == MOTE_OK) {
           }
           if (st != MOTE_EMPTY) {
               return 1;
           }
       }
       return (slow_count == 2 && fast_count == 4) ? 0 : 1;
   }

使用与仓库一致的严格编译选项直接编译并运行（Linux 或 macOS 去掉 ``.exe`` 后缀）：

.. code-block:: bash

   $ gcc -std=c99 -Wall -Wextra -Werror -pedantic -Wvla \
       -Imoteos/include -Imoteos/port -Imoteos/port/host \
       tutorial_01_ex.c moteos/src/mote.c moteos/port/host/host.c \
       -o tutorial_01_ex.exe
   $ ./tutorial_01_ex.exe

程序退出码为 0，终端输出如下：

.. code-block:: text

   250 ms  TICK #1
   500 ms  LED ON
   500 ms  TICK #2
   750 ms  TICK #3
   1000 ms  LED OFF
   1000 ms  TICK #4

观察 500 ms 和 1000 ms 两处输出顺序。同一时刻到期的槽按槽号升序入队，槽 0 绑定 ``EVT_SLOW``，槽 1 绑定 ``EVT_FAST``，因此 ``LED ON`` 与 ``LED OFF`` 总是排在同刻的 ``TICK`` 之前。

下一课
------

你已经完成了主机环境构建和双周期调度实验。在 :doc:`/tutorial/02_events_and_queue` 中，你将直接操作事件 FIFO，实验最新值覆盖、满队丢弃批量钩子与回调重入保护。
