# MoteOS v2

MoteOS is a single-core cooperative C99 event kernel for small MCUs. Each application owns its instance, event table and buffers. One foreground driver dispatches one handler per poll. One-shot delays and periodic events share numbered slots. Interrupts can post events and send copied messages.

## Run the host demo and tests

From the repository root with GCC, CMake and Ninja installed, run

```sh
cmake -S . -B build-v2 -G Ninja -DCMAKE_C_COMPILER=gcc
cmake --build build-v2 --target check
```

Run `./build-v2/blink.exe` on Windows or `./build-v2/blink` on Linux. The [host example](examples/host/main.c) advances simulated time by 500 ms and toggles the LED four times.

## Integrate

Compile `moteos/src/mote.c` and `moteos/port/mote_port.c`. Add `moteos/include`, `moteos/port` and exactly one of its cm0plus, cm3 or ch32v subdirectories to the include path. Define `MOTE_HZ` for the hardware clock and set the same flags in all units. The default build has a 16-event FIFO, eight slots, mail enabled and a fixed 1 ms tick. Enable `MOTE_TICKLESS=1` for segmented idle.

The measured 32-bit instance plus IRQ binding uses 312 B before application buffers and stack. The [test report](docs/test.md) gives separate kernel, port and linked sizes. See the [STM32F030 LED](examples/stm32f030/main.c), [CH32V003 low-power example](examples/ch32v003_lowpower/README.md), [API guide](docs/usage.md), [porting guide](docs/porting.md) and [migration table](docs/architecture.md). The latter guides are in Chinese.

The kernel uses Apache-2.0. See [LICENSE](LICENSE).
