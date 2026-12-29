动手教程
========

本部分包含五节循序渐进的动手课程。你将从主机上的定时点灯程序开始，依次实践事件队列、定时槽与回绕时钟、中断事务邮箱，最后将相同的事件处理代码接入 STM32 与 CH32V003 单片机工程。

学习路径
--------

每一课都构建一个可直接编译运行的程序，并给出终端输出用于核对结果。

1. :doc:`/tutorial/01_quickstart_host` 用 CMake 和 Ninja 构建仓库并运行主机定时点灯程序，然后亲手添加第二个周期事件。
2. :doc:`/tutorial/02_events_and_queue` 观察 :c:func:`mote_post`、:c:func:`mote_replace` 与 :c:func:`mote_hook` 在满队时的行为，并验证重入限制与指针借用规则。
3. :doc:`/tutorial/03_timers_and_slots` 在固定 2 格队列下对比三种满队策略，验证周期相位保持、取消与停止的差异以及 32 位时钟回绕。
4. :doc:`/tutorial/04_mailbox_isr` 使用主机中断模拟器触发 :c:func:`mote_send`，在前台用 :c:func:`mote_receive` 读取变长字节帧，并演练漏收后的 :c:enumerator:`MOTE_CORRUPT` 锁存与静止恢复。
5. :doc:`/tutorial/05_first_mcu_project` 对照 STM32F030、STM32F103 和 CH32V003 的真实工程代码，完成片上时钟绑定、串口中断收发与主循环接入。

环境准备
--------

前四课在主机上运行，不需要连接开发板。开始前确认终端中已安装以下工具。

- **C99 编译器。** Windows 使用 MinGW GCC，Linux 与 macOS 使用系统 GCC 或 Clang。仓库的 ``CMakeLists.txt`` 显式拒绝 MSVC。
- **CMake。** 版本不低于 3.16。
- **Ninja。** 用于执行仓库自带的回归测试目标 ``check``。

运行下面三条命令，确认工具链在当前终端中可用：

.. code-block:: bash

   $ gcc --version
   $ cmake --version
   $ ninja --version

若你打算完成第 5 课的片上编译，还需要对应芯片架构的交叉工具链（例如 ``arm-none-eabi-gcc`` 或 WCH RISC-V 工具链）以及芯片厂商提供的启动文件和器件头文件。

课程目录
--------

.. toctree::
   :maxdepth: 1

   01_quickstart_host
   02_events_and_queue
   03_timers_and_slots
   04_mailbox_isr
   05_first_mcu_project
