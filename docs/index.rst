MoteOS v2 中文教程与参考手册
============================

MoteOS v2 是面向 2 KB RAM、16 KB Flash 级单片机的 C99 协作式事件内核。
中断与外设负责投递事件或写入邮箱，前台循环在单栈上按轮次一次执行一个处理器。
事件、单次延时、周期计划和邮箱通知共用一个环形 FIFO，应用静态分配所有实例与缓冲区。

默认配置提供 16 项事件队列、8 个共享定时槽、开启事务邮箱与固定 1 ms 时基。
在 32 位交叉构建中，单个实例与向量绑定共占 312 B RAM，内核代码在 Cortex-M0+ 上占 1988 B，在 Cortex-M3 上占 1894 B，在 RV32IMC 上占 2454 B，在 RV32EC 上占 2546 B。

如何阅读本文档
--------------

本文档按四个相互独立的部分组织，每部分只承担一种职责。

- **动手教程** 。从零开始在主机上编译运行、练习队列与定时策略、编写事务邮箱，最后将工程部署到 STM32 与 CH32V003。见 :doc:`/tutorial/index` 。
- **核心原理** 。解释协作式单轮调度顺序、模时钟算术、Tickless 分段睡眠与从 v1 到 v2 的架构演进。见 :doc:`/explanation/index` 。
- **任务指南** 。面向移植到新芯片、开启 CH32V003 浅睡测流以及运行完整测试与资源审计的实操步骤。见 :doc:`/guides/index` 。
- **参考手册** 。完整的 C API 签名、调用者权限矩阵、状态码、编译配置宏与实测体积表。见 :doc:`/reference/index` 。

在本地构建本文档
----------------

在仓库根目录安装依赖并生成 HTML 站点。输出目录 ``build-docs`` 已被 ``.gitignore`` 忽略。

.. code-block:: sh

   python -m venv .venv-docs
   .venv-docs/Scripts/pip install -r docs/requirements.txt
   .venv-docs/Scripts/sphinx-build -W --keep-going -b html docs build-docs

在 Linux 或 macOS 上，将 ``.venv-docs/Scripts/`` 替换为 ``.venv-docs/bin/``。
构建完成后打开 ``build-docs/index.html`` 即可本地浏览。

文档目录
--------

.. toctree::
   :maxdepth: 2
   :caption: 第一部分：动手教程

   tutorial/index

.. toctree::
   :maxdepth: 2
   :caption: 第二部分：核心原理

   explanation/index

.. toctree::
   :maxdepth: 2
   :caption: 第三部分：任务指南

   guides/index

.. toctree::
   :maxdepth: 2
   :caption: 第四部分：参考手册

   reference/index
