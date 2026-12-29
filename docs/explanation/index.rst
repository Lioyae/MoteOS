核心原理
========

本部分从架构边界、调度算法、时钟结算和版本演进四个角度，解释 MoteOS v2 的运行机理与设计取舍。
每篇文档围绕一个独立主题展开，说明内核为什么采用当前的内存布局、状态机和并发边界，以及这些选择在 2 KB RAM 和 16 KB Flash 级单片机上换来了什么约束。

如果希望按步骤编译并运行第一个示例，请阅读 :doc:`/tutorial/index`。
如果准备移植到新芯片或测量浅睡电流，请查看 :doc:`/guides/index`。
如果需要快速查阅全部 API 签名、状态码与配置宏，请翻阅 :doc:`/reference/index`。

.. toctree::
   :maxdepth: 2

   architecture_and_execution
   time_and_tickless
   v1_to_v2_migration
