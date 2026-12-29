运行测试矩阵、交叉编译与静态资源审计
====================================

本指南说明如何在本地复现主机端 17 项 CTest 回归、多种子随机交错压测、消毒器、覆盖率、静态分析、多架构交叉编译、QEMU Cortex-M3 冒烟测试以及 Flash、RAM 和栈深度审计。完整的配置宏与目标平台字节表可查阅 :doc:`/reference/config_and_footprint` 。

运行主机 CMake 与 Ninja 测试矩阵
----------------------------------------------

前置工具要求为 CMake 3.16 及以上版本、Ninja，以及 MinGW GCC 或 Clang（ ``CMakeLists.txt`` 显式拒绝 MSVC，并强制开启 ``-std=c99`` 无扩展与 ``-Wall -Wextra -Werror -pedantic -Wvla`` ）。

在仓库根目录执行以下命令完成配置、编译和全量测试：

.. code-block:: sh

   cmake -S . -B build-v2 -G Ninja -DCMAKE_C_COMPILER=gcc
   cmake --build build-v2 --target check

如果已完成构建，也可以单独运行 CTest 查看失败输出：

.. code-block:: sh

   ctest --test-dir build-v2 --output-on-failure

``check`` 目标一共驱动 17 项 CTest 用例，涵盖 7 种内核配置、6 项非法配置编译拒绝、1 项主机例程、1 项 RV32E 算术 ABI 对照以及 2 项独立时钟模型：

.. list-table:: 主机端 17 项 CTest 测试目标
   :header-rows: 1
   :widths: 22 22 56

   * - CTest 名称
     - 类别
     - 编译配置与验证内容
   * - ``default``
     - 内核配置（1/7）
     - 默认配置（ ``MOTE_QUEUE=16`` 、 ``MOTE_SLOTS=8`` 、 ``MOTE_MAIL=1`` 、 ``MOTE_ASSERT=0`` 、 ``MOTE_TICKLESS=0`` ），运行 ``tests/main.c`` 。
   * - ``checked``
     - 内核配置（2/7）
     - ``MOTE_ASSERT=1`` ，启用全部内部断言检查。
   * - ``max``
     - 内核配置（3/7）
     - ``MOTE_QUEUE=255`` 、 ``MOTE_SLOTS=16`` ，容量上限与满槽扫描回归。
   * - ``min``
     - 内核配置（4/7）
     - ``MOTE_QUEUE=1`` 、 ``MOTE_SLOTS=1`` ，最小容量边界行为。
   * - ``no_mail``
     - 内核配置（5/7）
     - ``MOTE_MAIL=0`` ，验证关闭邮箱后的无邮箱路径与结构体裁剪。
   * - ``tickless``
     - 内核配置（6/7）
     - ``MOTE_TICKLESS=1`` ，主机端口下验证长睡路径 API 行为。
   * - ``small``
     - 内核配置（7/7）
     - ``MOTE_QUEUE=3`` 、 ``MOTE_SLOTS=4`` 、 ``MOTE_MAIL=0`` ，极小裁剪配置。
   * - ``queue_zero``
     - 编译拒绝（1/6）
     - ``MOTE_QUEUE=0`` ，预期编译失败（ ``WILL_FAIL TRUE`` ）。
   * - ``queue_over``
     - 编译拒绝（2/6）
     - ``MOTE_QUEUE=256`` ，预期编译失败。
   * - ``slots_zero``
     - 编译拒绝（3/6）
     - ``MOTE_SLOTS=0`` ，预期编译失败。
   * - ``slots_over``
     - 编译拒绝（4/6）
     - ``MOTE_SLOTS=17`` ，预期编译失败。
   * - ``invalid_mail``
     - 编译拒绝（5/6）
     - ``MOTE_MAIL=2`` ，预期编译失败。
   * - ``invalid_tickless``
     - 编译拒绝（6/6）
     - ``MOTE_TICKLESS=2`` ，预期编译失败。
   * - ``blink``
     - 主机例程
     - ``examples/host/main.c`` 链接 ``mote_default`` 运行。
   * - ``abi_model``
     - 算术对照
     - ``tests/rv32e/arithmetic.c`` 与 ``tests/rv32e/check.c`` ，用 10000 对输入校验 3 个 32 位辅助函数。
   * - ``clock_model``
     - 时钟模型（1 MHz）
     - ``tests/clock/model.c`` 链接生产版 ``mote_port.c`` 与 ``mote.c`` ， ``MOTE_HZ=1000000u`` 、 ``MOTE_TICKLESS=1`` 。
   * - ``clock_48mhz``
     - 时钟模型（48 MHz）
     - ``tests/clock/model.c`` 链接生产版 ``mote_port.c`` 与 ``mote.c`` ， ``MOTE_HZ=48000000u`` 、 ``MOTE_TICKLESS=1`` ，覆盖真实 24 位限幅。

执行多种子随机交错验证
----------------------

每个 ``test_<配置>`` 可执行文件默认先运行种子 ``1`` 、 ``2`` 、 ``3`` ，随后检查环境变量 ``MOTE_TEST_SEED`` 并追加运行该指定种子。每个种子在 ``trace()`` 中执行 4000 步随机入队、替换、轮询操作，通过 :c:var:`mote_host` 在最外层开中断点注入模拟生产中断，并与独立线性 FIFO 参考模型逐条比对。

与 CI（ ``.github/workflows/build.yml`` ）一致，对 ``test_default`` 跑满种子 ``1..20`` ，对 ``test_max`` 跑满种子 ``1..10`` 。

在 Linux 或 MSYS2 Bash 下执行：

.. code-block:: sh

   for i in $(seq 1 20); do
     MOTE_TEST_SEED=$i ./build-v2/test_default || exit 1
   done
   for i in $(seq 1 10); do
     MOTE_TEST_SEED=$i ./build-v2/test_max || exit 1
   done

在 Windows PowerShell 下执行：

.. code-block:: powershell

   1..20 | ForEach-Object {
       $env:MOTE_TEST_SEED = $_
       .\build-v2\test_default.exe
       if ($LASTEXITCODE -ne 0) { exit 1 }
   }
   1..10 | ForEach-Object {
       $env:MOTE_TEST_SEED = $_
       .\build-v2\test_max.exe
       if ($LASTEXITCODE -ne 0) { exit 1 }
   }
   Remove-Item Env:MOTE_TEST_SEED

运行消毒器、行覆盖率与静态分析
------------------------------

AddressSanitizer 与 UndefinedBehaviorSanitizer
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

在支持 ASan 和 UBSan 的 Linux GCC 或 Clang 环境下，启用消毒器编译并运行全部 17 项测试及 5 轮随机种子：

.. code-block:: sh

   cmake -S . -B build-san -G Ninja \
     -DCMAKE_C_FLAGS="-Werror -fsanitize=address,undefined -fno-omit-frame-pointer"
   cmake --build build-san
   ctest --test-dir build-san --output-on-failure
   for i in $(seq 1 5); do
     MOTE_TEST_SEED=$i ./build-san/test_default || exit 1
   done

行覆盖率审计（gcovr 85% 门槛）
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

使用 ``--coverage -O0`` 单独构建并执行测试，再调用 ``gcovr`` 排除 ``tests`` 与构建目录，按 85% 行覆盖率门槛校验：

.. code-block:: sh

   cmake -S . -B build-cov -G Ninja -DCMAKE_C_FLAGS="-Werror --coverage -O0"
   cmake --build build-cov
   ctest --test-dir build-cov --output-on-failure
   gcovr --root . --exclude tests --exclude 'build.*' \
     --merge-mode-functions=separate \
     --fail-under-line 85 --print-summary

仓库当前实测基线为行覆盖率 ``402/418`` （ ``96.2%`` ）、函数 ``50/52`` 、分支 ``238/281`` 。

静态分析（cppcheck）
~~~~~~~~~~~~~~~~~~~~~~~~~~~~

针对内核源码与主机端口运行 ``cppcheck`` ，将告警、性能与可移植性问题全部视为失败：

.. code-block:: sh

   cppcheck --enable=warning,performance,portability --std=c99 \
     --inline-suppr --error-exitcode=1 \
     -Imoteos/include -Imoteos/port -Imoteos/port/host moteos/src moteos/port/host

运行交叉编译、符号审计与 QEMU 冒烟测试
--------------------------------------------

``tests/cross.py`` 在仓库根目录统一执行目标板交叉编译、段体积门禁、禁用符号检查和 QEMU Cortex-M3 冒烟验证。运行前安装 ``arm-none-eabi-gcc`` （含配套 binutils）、RISC-V 交叉工具链（默认前缀 ``riscv-none-elf-`` ，可通过 ``--rv`` 指定）、Python 3 和 ``qemu-system-arm`` 。

无厂商 SDK 的基础矩阵运行
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

如果本机未准备厂商 SDK，直接运行基础矩阵（对 CH32V 使用 ``tests/stubs`` 桩头文件）：

.. code-block:: sh

   python tests/cross.py --rv riscv-none-elf-

如果本机 RISC-V 工具链前缀不同（例如 Windows 下的 ``riscv32-pico-elf-`` ），通过 ``--rv riscv32-pico-elf-`` 指定。该命令会依次执行以下检查：

1. 5 组非法端口配置的编译拒绝验证（未定义 ``MOTE_HZ`` 、 ``MOTE_HZ=0`` 、 ``MOTE_HZ=1234567`` 、 ``MOTE_MIN_CYCLES=48001`` 、 ``MOTE_VECTOR_ENABLE=2`` ）。
2. ``cm0plus`` 、 ``cm3`` 、 ``ch32v`` 三个架构在 ``fixed`` 、 ``tickless`` 、 ``max`` 三种模式下的目标文件编译、体积门禁和最小链接。
3. 扫描每个目标文件与 ELF 的 ``nm`` 符号表和 ``objdump -dr`` 反汇编，如果出现堆内存函数（ ``malloc`` 、 ``calloc`` 、 ``free`` 、 ``realloc`` ）或 64 位软除法与取余辅助调用（ ``__aeabi_[ul]*ldivmod`` 、 ``__(?:u?div|u?mod|u?divmod)di[34]`` ），脚本立刻报错终止。
4. 启动两次 ``qemu-system-arm`` （板型 ``stm32vldiscovery`` ，CPU ``cortex-m3`` ，60 秒超时，开启 semihosting），分别运行固定拍 24 MHz 镜像（ ``qemu-fixed.elf`` ）和 tickless 24 kHz 加速镜像（ ``qemu-tickless.elf`` ）。 ``tests/qemu/cm3/main.c`` 要求 1000 ms 周期任务恰好触发 3 次、退出时逻辑时刻落在 ``3000..4000`` ms 且丢弃计数为 0，满足后输出 ``QEMU_PASS`` 才算通过。

接入真实厂商 SDK 的完整矩阵运行
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

仓库不分发厂商 SDK。要额外编译 STM32F103、STM32F030、CH32V003（含 RV32IMC 和 RV32EC 两套 ABI 以及低功耗静默配置），先拉取与 CI 一致的上游版本：

.. code-block:: text

   CMSIS_5          55b19837f5703e418ca37894d5745b1dc05e4c91
   cmsis-device-f1  c8e9a4a4f16b6d2cb2a2083cbe5161025280fb22
   cmsis-device-f0  v2.3.7
   openwch/ch32v003 2ac68039c911e0313e2625811b631a8e9e55b9c0

随后通过 ``--wch`` 、 ``--f0`` 、 ``--st`` 传入头文件和所需厂商源文件目录（ ``--wch`` 需包含 ``core_riscv.c`` 、 ``system_ch32v00x.c`` 、 ``ch32v00x_rcc.c`` 及相关头文件目录； ``--st`` 与 ``--f0`` 需包含 CMSIS Core、器件包头和对应 ``system_stm32*.c`` ）：

.. code-block:: sh

   python3 tests/cross.py \
     --wch "$SDK/Core" "$SDK/Peripheral/inc" "$SDK/Debug" "$SDK/Peripheral/src" "$DEMO" \
     --f0 /tmp/cmsis5/CMSIS/Core/Include /tmp/cmsis-f0/Include /tmp/cmsis-f0/Source/Templates \
     --st /tmp/cmsis5/CMSIS/Core/Include /tmp/cmsis-f1/Include /tmp/cmsis-f1/Source/Templates

解读 build-cross 产出并审计资源预算
------------------------------------------------

``tests/cross.py`` 默认将全部中间产物和审计报告写入 ``build-cross/`` （可通过 ``--out`` 修改目录）。每个编译目标都会生成以下文件：

- ``*.sections`` 。 ``size -A`` 原始输出，脚本将 ``.text`` 、 ``.isr_vector`` 、 ``.highcode`` 归为代码， ``.rodata`` 与 ``.srodata`` 归为常量， ``.data`` 与 ``.sdata`` 归为初值数据， ``.bss`` 与 ``.sbss`` 归为零初始化数据。
- ``*.su`` 。GCC ``-fstack-usage`` 生成的每个函数静态单帧栈用量（字节）。
- ``*.symbols`` 。 ``nm`` 导出的符号列表，用于核对强弱符号解析和外部依赖。
- ``*.asm.txt`` 。 ``objdump -dr`` 反汇编文本，用于核对关中断指令序列、向量入口及库函数调用。
- ``*.map`` 。链接器内存映射文件，用于确认最终段布局、向量表地址与段回收结果。

审计资源预算时，逐项核对以下三类指标：

1. **Flash 预算** 。脚本对 ``fixed`` 模式强制执行单对象门禁，内核 ``mote.o`` 必须小于 ``2560 B`` ，固定拍端口 ``mote_port.o`` 必须小于 ``512 B`` 。参考实测值中，内核在 ``cm3`` 为 ``1894 B`` 、 ``cm0plus`` 为 ``1988 B`` 、 ``ch32v`` 与 ``sdk-imc`` 为 ``2454 B`` 、 ``sdk-ec`` 为 ``2546 B`` ；固定拍端口在 ``cm3`` 为 ``216 B`` 、 ``cm0plus`` 为 ``264 B`` 、 ``sdk-ec`` 为 ``436 B`` 、 ``sdk-imc`` 为 ``460 B`` 。开启 ``MOTE_TICKLESS=1`` 后，CH32V SDK 端口体积会高于 ``512 B`` （ ``sdk-imc`` 为 ``664 B`` ， ``sdk-ec`` 为 ``704 B`` ）。
2. **RAM 预算** 。脚本要求默认 ``fixed`` 最小样本总 RAM 小于 ``512 B`` 。默认配置下实测为 ``312 B`` ，由 ``308 B`` 的 :c:type:`mote_t` 实例（队列 ``128 B`` 、槽表 ``128 B`` 、其余状态与对齐 ``52 B`` ）和 ``4 B`` 的端口全局路由指针组成。32 位目标上的只读事件表每项占 ``12 B`` （关闭邮箱后为 ``8 B`` ）；每个邮箱另需 ``24 B`` 描述符、 ``depth`` 字节长度表和 ``depth * width`` 字节数据区。
3. **最坏调用链栈深度** 。 ``.su`` 中的单函数最大值（例如 ``schedule`` 36 到 64 B、 ``mote_poll`` 56 B、 ``SysTick_Handler`` 40 到 64 B）不能直接当作总栈深。按实际嵌套路径逐层相加：

   - 主循环路径为 :c:func:`mote_loop` 调用 :c:func:`mote_poll` ，再进入计划扫描与入队，随后在锁外调用应用事件处理器或丢弃钩子。
   - 睡眠路径为 :c:func:`mote_sleep` 调用 :c:func:`mote_wait` ，再进入重装与 :c:func:`mote_sync` 。
   - 时基中断路径为 ``SysTick_Handler`` 调用 :c:func:`mote_systick_irq` 与 :c:func:`mote_sync` ，并叠加硬件异常压栈现场、更高优先级嵌套 ISR、WCH ``_WFE_`` 及 32 位运行库函数（Cortex-M0+ 上的 ``__aeabi_uidivmod`` 或 RV32E 上的 ``__mulsi3`` 、 ``__udivsi3`` 、 ``__umodsi3`` ）。
   - 在目标硬件上务必使用栈填充高水位法复核最终余量，因为编译器 ``.su`` 不包含外部汇编库和不可见间接调用的动态峰值。
