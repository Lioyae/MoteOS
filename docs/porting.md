# 从板级时钟接入 MoteOS

## 先确定编译边界

裸机工程仅需 `moteos/src/mote.c` 和 `moteos/port/mote_port.c`。包含目录为 `moteos/include`、`moteos/port` 和一个具体端口目录。应用按需包含 `mote_storage.h` 和 `mote_systick.h`。Host 使用 `moteos/port/host/host.c` 代替片上端口，显式 `mote_advance` 推进时间，模拟单核中断。Host 等待仅记录闹钟或执行已安排的唤醒，因此用 poll 单步驱动。

| 目标 | 端口目录 | 例程及前提 |
|---|---|---|
| STM32F030x6 | cm0plus | [PA5 点灯](../examples/stm32f030/main.c)，Cortex-M0 指令集，8 MHz HSI，CMSIS Core 与 F0 器件包 |
| CIU32F003 | cm0plus | [PB1、PB0、UART1](../examples/ciu32f003/main.c)，标准外设库，使用板级 RCH_VALUE。当前机器缺这套 SDK |
| STM32F103 | cm3 | [PC13、PC14、USART1](../examples/stm32f103/main.c)，CMSIS Core、F1 器件包和其 system 源文件，核对实际 HCLK |
| CH32V003 | ch32v | [PC0、PC1、USART1](../examples/ch32v003/main.c)和[浅睡测量](../examples/ch32v003_lowpower/README.md)。加入 WCH Core、Peripheral、用户头和板级时钟源码，启用 SysTick 线 |
| 自有外设 | 自建目录 | [模板](../moteos/port/mote_port_template.c)配合板级 mote_port.h；只编译自选实现 |

所有翻译单元共用 `mote_config.h` 和相同的 -D 选项。队列、定时表和邮箱开关改变 ABI，改完要全量重编。建议 GCC 开 `-std=c99 -Wall -Wextra -Werror -pedantic -Wvla -Os -ffreestanding`，供应商头用 -isystem。WCH Core 的独立运行库源文件采用其 GNU 方言。

## 启动与交接

1. 保持生产中断关闭。确定启动代码的时钟和栈，调用系统时钟更新函数，确认处理器计数频率与全工程宏 `MOTE_HZ` 一致。它必须为 1000 的整数倍，一拍至少 2 个周期。
2. 静态分配实例及邮箱，调用 init，注册计划。调用 `mote_bind(&os)` 时驱动停止旧拍、清设备和挂起标志并装载第一拍。物理时基只绑定一个实例，重复绑定返回 MOTE_BUSY。CH32V 再调用 `NVIC_EnableIRQ(SysTick_IRQn)`。初始化外设后使能业务 IRQ，进入前台循环。
3. 核查映射文件和最终向量表的入口地址。ARM 和 WCH 端口默认均提供强 `SysTick_Handler`，可直接覆盖启动文件的弱别名。若工程已有自有强入口或板厂需要专用中断属性，定义 `MOTE_VECTOR_ENABLE=0`（由应用唯一的 SysTick 入口调用一次 `mote_systick_irq()`），或按需覆盖 `MOTE_VECTOR`。处理器入口的中断 ABI 与启动代码须相符。WCH 默认普通 machine，厂商 fast 工具链按对应启动文件覆盖 `MOTE_VECTOR`。旧工程中其他 tick 增量、SysTick_Config 和读取 COUNTFLAG 的调试代码都要撤掉。
4. 停机先禁止生产者、等待处理器退出，调用 `mote_unbind()` 完成末次入账，清掉旧路由。变频、重启或切换实例时重新验证分频和首拍。时钟未绑定时该实例的硬件时间不走。

板级中断只做最短处理，例如读出 UART 数据寄存器，将字节用 send 交给专属邮箱。邮箱回调一次拿一封。串口演示等待发送寄存器就绪，量产高波特率场景应对发送等待设独立预算，并通过 TX 中断管理输出。

## 端口的四个操作

- `mote_lock` 返回进入前的屏蔽值，零表示已开中断。`mote_unlock` 精确恢复。两者提供编译器屏障。Cortex-M 用 PRIMASK，WCH 编码保存 mstatus 的 0x88 位组（开中断返回零）。只允许可被此锁屏蔽的生产者；NMI 和故障入口不调用内核。
- `mote_sync` 在锁内把可以观测的硬件进度推进到当前实例。固定拍按读取并确认的回绕标志记一毫秒，余数一直留在计数器里。tickless 每次读取标志、位置、标志，第二次见跨界就重取位置。对比已结算位置，先合并周期余数，再用 32 位商余转换。旧 IRQ 在计数未动时增量为零。
- `mote_wait` 进入和退出均持锁。等待前队列为空、无未报丢弃且最近计划未到。ARM 在 PRIMASK 下执行 DSB、WFI、ISB。CH32V003 在本次 SDK 上使用浅睡 pending 转事件和单次 WFE，恢复原控制字，允许旧事件导致早醒。SDK 的 WFE 代码位于 .highcode，启动文件必须完成复制。禁用深睡。未提供该宏时走 SDK 的 __WFI 后再次屏蔽，允许 ISR 先运行。保持计数器和唤醒源可用。移植其他型号时先复核等待序列。
- 开启 `MOTE_ASSERT=1` 时实现 `mote_assert_fail`，默认板级实现停在故障点。Host 断言会 abort。

## 配置 tickless

默认固定拍。`MOTE_TICKLESS=1` 允许长拍。设 C = MOTE_HZ / 1000。可装入的毫秒上限为硬件最大周期数与 (UINT32_MAX − C) / 2 的较小值除以 C 后向下取整。ARM SysTick 的 LOAD 有 24 位，48 MHz 时可装 349 整毫秒，350 ms 分两段。无未来工作也按上限维护时间。V003 用 SDK 的 32 位计数和比较字段，其他 WCH 器件自行检查头、宽度和自动重载语义。

锁内停表后结算旧段，若已跨毫秒则返回前台重新计算；否则新段为 min(剩余毫秒, 上限) × C − 余数。任何早醒都先对账，再恢复固定拍。若短段低于 `MOTE_MIN_CYCLES`，装回完整拍并放弃这次等待。默认下限 2 仅满足寄存器编码，实板应按测得的最慢服务路径上调。设置过大可能增加抖动。固定拍需要在下一次匹配前至少消费一次标志，短段要求更紧。

**误差边界**。停表至重启之间的时间没有独立计数器补偿。若每次切换盲区上界是 G 个 CPU 周期，N 次切换累计漏计上界为 N×G 个周期，另加采样和硬件起拍量化。每次睡眠通常切换两次。只要同一标志可在读清前发生两次匹配，漏计的圈数就不可恢复。用逻辑分析仪同时采集临界区、发送最大格、满队替换、定时相位、重装和 GPIO 唤醒标志，确认采样间隔、最长 ISR 链和临界区能分辨每次匹配。超窗后停止生产源并静止重建时基。停钟深睡需要额外连续时源。

## 上板验收记录

记录板型、芯片修订、实际时钟、工具链与 ABI、向量地址、波特率、编译配置和固件标识。先验证中断计数与 LED 周期，再用 1/16/255 队列和最宽 255 B 消息量锁长。最后单独测静默电流、外部唤醒、重复早醒累计漂移、WFE 事件和最短余拍。板级脚本与启动文件由对应 BSP 提供。
