任务指南
========

本节提供面向具体工程任务的操作步骤。如果你刚接触 MoteOS v2，先阅读 :doc:`/tutorial/index` 完成上手练习。如果你需要查询函数签名或配置宏细节，直接查阅 :doc:`/reference/index` 。

本节包含以下三篇任务指南：

- 接入内置端口、替换中断向量或从零编写自定义定时器 HAL，参见 :doc:`/guides/porting` 。
- 开启 tickless 浅睡、校准最短服务窗口并在 CH32V003 上完成功耗实测，参见 :doc:`/guides/lowpower_tickless` 。
- 在主机端执行全量测试矩阵、消毒器、覆盖率、交叉编译与静态资源审计，参见 :doc:`/guides/testing_and_budget` 。

.. toctree::
   :maxdepth: 2

   porting
   lowpower_tickless
   testing_and_budget
