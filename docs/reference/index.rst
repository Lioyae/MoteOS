参考手册
========

本部分列出 MoteOS v2 的全部公开 C 接口、调用者权限、状态码、编译配置宏与静态资源实测数据。
内容与仓库头文件、核心实现和构建验证记录保持逐项对应。

- :doc:`/reference/api` 给出全部公共类型、宏、核心函数、SysTick 绑定接口、HAL 契约与主机模拟端口接口的精确声明、参数约束、返回值条件与调用上下文。
- :doc:`/reference/config_and_footprint` 给出全部编译配置宏的默认值与合法范围、ABI 一致性规则、32 位静态 RAM 拆分以及交叉编译 Flash、栈与链接 ELF 实测数据。

如需了解调度顺序、模时钟算术或低功耗设计取舍，查阅 :doc:`/explanation/index`。
如需按步骤完成板级移植、浅睡测流或本地测试复现，查阅 :doc:`/guides/index`。

.. toctree::
   :maxdepth: 2

   api
   config_and_footprint
