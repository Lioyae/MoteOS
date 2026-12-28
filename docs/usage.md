# 使用 MoteOS v2

## 让时钟驱动第一件事

下面是 [Host 示例](../examples/host/main.c) 的完整程序。四轮各推进 500 ms，每次轮询将一次到期转为事件并消费。将时钟推进换成硬件绑定，就能把相同处理器放上 MCU。

```c
/* SPDX-License-Identifier: Apache-2.0 */
#include <stdio.h>
#include "mote_storage.h"
#include "mote_port.h"

static mote_t os;
static unsigned blinks;

static void toggle(mote_t *m, uint16_t id, void *arg, void *ctx)
{
    uint32_t now;
    (void)id;
    (void)arg;
    (void)ctx;
    if (mote_now(m, &now) == MOTE_OK) {
        ++blinks;
        printf("%lu ms  LED %s\n", (unsigned long)now, blinks & 1u ? "ON" : "OFF");
    }
}

static const mote_entry_t events[] = { MOTE_ENTRY(toggle, NULL) };

int main(void)
{
    unsigned i;
    if (mote_init(&os, events, 1, 0) != MOTE_OK ||
        mote_every(&os, 0, 0, NULL, 500, MOTE_DROP) != MOTE_OK) {
        return 1;
    }
    for (i = 0; i < 4; ++i) {
        mote_advance(&os, 500);
        if (mote_poll(&os) != MOTE_OK) {
            return 1;
        }
    }
    return blinks == 4 ? 0 : 1;
}
```

`mote.h` 声明业务 API。分配实例的源文件包含 `mote_storage.h`。后者只给编译器提供布局，应用通过 API 读写。表中下标就是事件 ID，表长范围 0..65535；空表允许 NULL，空处理器代表未注册。应用保证表、上下文、实例和每个邮箱的地址稳定。禁止复制活动实例。再次初始化前停掉所有中断源，解除硬件绑定，等回调退出，回收未完成的借用参数。初始化全表通过校验才会清空箱和实例。

## 选择投递方式

| 场景 | 操作 | 接受条件 |
|---|---|---|
| 按次消费 | `mote_post(m, id, arg)` | 队尾还有空间 |
| 刷新最新值 | `mote_replace(m, id, arg)` | 从尾向前找到同 ID 时仅换参数，否则追加 |
| 稍后执行一次 | `mote_once(m, slot, id, arg, ms, policy)` | 槽空或原有单次可覆盖 |
| 按相位执行 | `mote_every(m, slot, id, arg, ms, policy)` | 前台登记或覆盖该槽 |
| 跨作用域传值 | `mote_send(m, id, src, len)` | 邮箱和 FIFO 均有余位 |

例如队列已有 A1、B、A2，调用 mote_replace(A3) 后仍按 A1、B、A3 消费。普通参数按指针借用，允许 NULL。对象要存活到全部计划、在队事件和正在执行的处理器释放引用。停止计划或覆盖最新参数都不能证明其他引用已经结束。

**执行顺序**。开中断的前台调用 `mote_poll`。逐次取最早到期的槽，按逾期量降序、同刻按槽号升序，每槽每轮最多试一次。之后取走本轮丢弃批次并解锁报告，再在锁内弹出最多一项，解锁执行。钩子后才释放一个队列位置，处理器新投的事件要等下一轮。`MOTE_OK` 表示有进展，`MOTE_EMPTY` 表示本轮空闲。轮询、睡眠和注钩在回调内重入返回 `MOTE_BUSY`。

`mote_sleep` 持锁复核队列、钩子和截止；已有待办或入口屏蔽中断时返回 BUSY。应用可以先做自己的前台工作，再按需调用 sleep。`mote_loop` 在空轮后自行尝试等待，遇到驱动错误返回。单个处理器须及时返回。ISR 可投递、最新覆盖、发信、读取时间、截止和丢弃总数，以及通过 once/cancel 修改单次计划。ISR 和钩子都不能代替邮箱处理器收信。

## 计划、满队与回绕

时间单位为毫秒，间隔在 1..2147483647。槽号是应用分配的静态键，同一个 ID 可以用多个槽。一次投递策略 `MOTE_RETRY` 在满队时推至本次 now + 1，等待期间不计丢失。`MOTE_DROP` 丢弃本次并计一，`MOTE_LATEST` 使用队尾替换规则。周期只支持后两种，漏拍只尝试一次，随后回到相位线上。周期 10 在 23 首次得到服务，下一次截止仍为 30。

`mote_cancel` 只撤销单次，遇到活动周期返回 BUSY。`mote_stop` 可以停止任意计划。`mote_restart` 要求槽仍活动，从当前时刻重新计时，同时更新原有周期。取消和停止均只影响尚未入队的工作。空槽返回 `MOTE_NOT_FOUND`。计划登记成功仅表示取得该槽，满队处置发生在到期入队时。

`mote_now` 给出 uint32 模时钟。`mote_next` 写出 `mote_due_t`，valid 为假表示无计划，valid 为真且 ms 为零表示已到期。0xFFFFFFFF 可作为绝对截止。服务间隔和任一计划逾期量必须小于半圈。驱动时持续保持中断可用。

`mote_drops` 读取累计值。队列或邮箱容量耗尽返回 `MOTE_FULL`，一次最终拒绝只加一。`mote_hook(m, fn, ctx)` 注册观察器，传 NULL 解除。注册会清待报批次，累计保留。回调参数依次是实例、累计、本批次数、最后失败 ID、上下文。计数模 2³²，待报告标志单独保存，回绕到零仍有报告。钩子里重投的失败留到下一轮。

## 用邮箱接收中断数据

下面定义两个 8 字节格，ID 0 由邮箱独占。让初始化使用这张表。ISR 可在局部数组离开作用域前调用 `mote_send(&os, 0, bytes, n)`。调用者保证缓冲区真实、互不重叠且无并发改写。

```c
static uint8_t buf[16], lengths[2];
static mote_box_t box = {buf, lengths, sizeof buf, 2, 2, 8, 0, 0};
static void consume(mote_t *m, uint16_t id, void *arg, void *ctx)
{
    uint8_t dst[8], len;
    (void)arg;
    (void)ctx;
    if (mote_receive(m, id, dst, sizeof dst, &len) == MOTE_OK) {
        /* 在此处理 dst[0..len-1]，返回后栈缓冲失效。 */
    }
}

static const mote_entry_t inbox[] = {{consume, NULL, &box}};
```

描述符依次给数据区、长度表、字节容量、长度表项数、深度、格宽和两个内部游标。深度和格宽各 1..255。每个邮箱只能绑定到一个实例的一项。长度为 1..格宽。普通投递、replace 和计划均拒绝通知 ID。发送按字节拷贝，队列与箱同时提交。邮箱描述符、消息存储和长度表在活动期间由内核独占。

一个通知只成功接收一次。MOTE_TOO_SMALL 返回所需长度，立即用足够大的目标重试；重复取或回调外取返回 MOTE_EMPTY。通知返回时仍有未收件会触发诊断，生产版返回 MOTE_CORRUPT 并锁存，后续驱动和投递被拒绝。关闭生产源后解绑、静止重置，再启用生产源。表项和普通参数的迁移示例见[架构与迁移](architecture.md)。
