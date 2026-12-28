"""在仓库根目录运行。编译、段统计、符号检查和 QEMU 冒烟。"""
import argparse
from pathlib import Path
import re
import shutil
import subprocess

parser = argparse.ArgumentParser()
parser.add_argument("--rv", default="riscv-none-elf-")
parser.add_argument("--wch", nargs="+", help="WCH Core、外设和用户头目录")
parser.add_argument("--st", nargs="+", help="CMSIS Core 和 STM32F1 器件头目录")
parser.add_argument("--f0", nargs="+", help="CMSIS Core 和 STM32F0 器件头、时钟源码目录")
parser.add_argument("--out", default="build-cross")
args = parser.parse_args()
out = Path(args.out)
out.mkdir(parents=True, exist_ok=True)
arm = "arm-none-eabi-"
rv = args.rv
common = ["-std=c99", "-Wall", "-Wextra", "-Werror", "-pedantic", "-Wvla",
          "-Os", "-ffreestanding", "-fstack-usage", "-Imoteos/include", "-Imoteos/port"]
kernel = "moteos/src/mote.c"
port = "moteos/port/mote_port.c"
boards = [
    ("cm0plus", arm, ["-mcpu=cortex-m0plus", "-mthumb"]),
    ("cm3", arm, ["-mcpu=cortex-m3", "-mthumb"]),
    ("ch32v", rv, ["-march=rv32imc_zicsr_zifencei", "-mabi=ilp32"]),
]
modes = {"fixed": [], "tickless": ["-DMOTE_TICKLESS=1"],
         "max": ["-DMOTE_QUEUE=255", "-DMOTE_SLOTS=16", "-DMOTE_ASSERT=1"]}
forbidden = re.compile(r"(__aeabi_[ul]*ldivmod|__(?:u?div|u?mod|u?divmod)di[34]|\b(?:malloc|calloc|free|realloc)\b)")


def run(cmd):
    return subprocess.check_output(cmd, text=True, errors="replace")


def measure(prefix, obj):
    raw = run([prefix + "size", "-A", obj])
    obj.with_suffix(".sections").write_text(raw, encoding="utf8")
    fields = [0, 0, 0, 0]
    for section, size in re.findall(r"^(\.\S+)\s+(\d+)", raw, re.M):
        for i, group in enumerate(((".text", ".isr_vector", ".highcode"), (".rodata", ".srodata"),
                                   (".data", ".sdata"), (".bss", ".sbss"))):
            if section.startswith(group):
                fields[i] += int(size)
    symbols = run([prefix + "nm", obj])
    disasm = run([prefix + "objdump", "-dr", obj])
    obj.with_suffix(".symbols").write_text(symbols, encoding="utf8")
    obj.with_suffix(".asm.txt").write_text(disasm, encoding="utf8")
    if forbidden.search(symbols + disasm):
        raise RuntimeError(str(obj) + " unexpected runtime dependency")
    print(obj.name, *fields)
    return sum(fields[:3]), fields[2] + fields[3]


def compile_one(name, prefix, flags, source):
    obj = out / (name + ".o")
    run([prefix + "gcc", *common, *flags, "-c", source, "-o", obj])
    return obj, measure(prefix, obj)


def link(name, prefix, flags, objects, options, runtime=("-lgcc",)):
    elf = out / (name + ".elf")
    run([prefix + "gcc", *flags, "-nostdlib", *options, "-Wl,-Map=" + str(elf.with_suffix(".map")),
         *objects, *runtime, "-o", elf])
    measure(prefix, elf)
    return elf


def vendor(prefix, flags, paths, name):
    # 供应商独立编译。WCH Core 用 GNU asm，并为 WFE 提供 .highcode。
    source = next(Path(p) / name for p in paths if (Path(p) / name).is_file())
    obj = out / (flags[0].split("=")[-1] + "-" + source.stem + ".o")
    run([prefix + "gcc", *flags, "-Os", "-ffreestanding", "-std=gnu99", "-ffunction-sections",
         "-fdata-sections", "-c", source, "-o", obj])
    measure(prefix, obj)
    return obj


def reject_config():
    strict = [f for f in common if f != "-fstack-usage"]
    for macros in ([], ["-DMOTE_HZ=0"], ["-DMOTE_HZ=1234567"],
                   ["-DMOTE_HZ=48000000", "-DMOTE_MIN_CYCLES=48001"],
                   ["-DMOTE_HZ=48000000", "-DMOTE_VECTOR_ENABLE=2"]):
        cmd = [arm + "gcc", *strict, *boards[0][2], "-Imoteos/port/cm0plus", *macros, "-fsyntax-only", port]
        result = subprocess.run(cmd, capture_output=True)
        if not result.returncode or b"#error" not in result.stderr:
            raise RuntimeError("invalid configuration " + str(macros))


def smoke():
    for mode, hz in (("fixed", 24000000), ("tickless", 24000)):
        flags = boards[1][2] + ["-Imoteos/port/cm3", f"-DMOTE_HZ={hz}u", *modes[mode]]
        objects = []
        for src in (kernel, port, "tests/qemu/cm3/startup.c", "tests/qemu/cm3/main.c"):
            obj, _ = compile_one("qemu-" + mode + "-" + Path(src).stem, arm, flags, src)
            objects.append(obj)
        elf = link("qemu-" + mode, arm, flags, objects, ["-T", "tests/qemu/cm3/link.ld"])
        cmd = ["qemu-system-arm", "-M", "stm32vldiscovery", "-cpu", "cortex-m3",
               "-nographic", "-monitor", "none", "-semihosting-config", "enable=on,target=native",
               "-kernel", str(elf)]
        result = subprocess.run(cmd, capture_output=True, timeout=60)
        log = (result.stdout + result.stderr).decode(errors="replace")
        print(mode, log.strip())
        if "QEMU_PASS" not in log or "QEMU_FAIL" in log:
            raise RuntimeError(mode)


def includes(paths):
    return [x for path in paths for x in ("-isystem", path)]


reject_config()
print("file text rodata data bss")
for arch, tool, abi in boards:
    print(run([tool + "gcc", "--version"]).splitlines()[0])
    flags = abi + ["-Imoteos/port/" + arch, "-DMOTE_HZ=48000000u"]
    if tool == rv:
        flags.append("-Itests/stubs")
    for mode, options in modes.items():
        tag = arch + "-" + mode
        objects = []
        total_ram = 0
        for source in (kernel, port, "tests/footprint.c"):
            obj, (flash, ram) = compile_one(tag + "-" + Path(source).stem, tool, flags + options, source)
            objects.append(obj)
            total_ram += ram
            if mode == "fixed":
                if source == kernel and flash >= 2560:
                    raise RuntimeError(tag + " kernel >= 2560 B")
                if source == port and flash >= 512:
                    raise RuntimeError(tag + " port >= 512 B")
        if mode == "fixed":
            if total_ram >= 512:
                raise RuntimeError(tag + " RAM >= 512 B")
            link(tag, tool, flags, objects, ["-Wl,-e,main"])
    if arch == "cm3" and args.st:
        board_flags = boards[1][2] + ["-Imoteos/port/cm3", "-DMOTE_HZ=72000000u"] + includes(args.st)
        app, _ = compile_one("stm32f103", arm, board_flags + modes["tickless"], "examples/stm32f103/main.c")
        system = vendor(arm, board_flags + ["-DSTM32F103xB"], args.st, "system_stm32f1xx.c")
        systick, _ = compile_one("stm32f103-port", arm, board_flags + modes["tickless"], port)
        link("stm32f103", arm, board_flags, [out / "cm3-tickless-mote.o", systick, app, system],
             ["-Wl,-e,main,--gc-sections,-u,SysTick_Handler,-u,USART1_IRQHandler"])

if args.f0:
    flags = ["-mcpu=cortex-m0", "-mthumb", "-Imoteos/port/cm0plus", "-DMOTE_HZ=8000000u"] + includes(args.f0)
    objects = []
    for source in (kernel, port, "examples/stm32f030/main.c"):
        obj, _ = compile_one("stm32f030-" + Path(source).stem, arm, flags, source)
        objects.append(obj)
    objects.append(vendor(arm, flags + ["-DSTM32F030x6"], args.f0, "system_stm32f0xx.c"))
    link("stm32f030", arm, flags, objects, ["-Wl,-e,main,--gc-sections,-u,SysTick_Handler"])

if args.wch:
    for arch, abi in [("imc", boards[-1][2]), ("ec", ["-march=rv32ec_zicsr_zifencei", "-mabi=ilp32e"])]:
        flags = abi + ["-Imoteos/port/ch32v", "-DMOTE_HZ=48000000u"] + includes(args.wch)
        for mode, options in modes.items():
            for source in [kernel, port, "tests/footprint.c"]:
                _, (size, ram) = compile_one("sdk-" + arch + "-" + mode + "-" + Path(source).stem, rv, flags + options, source)
                if mode == "fixed":
                    if source == kernel and size >= 2560:
                        raise RuntimeError(arch + " SDK kernel >= 2560 B")
                    if source == port and size >= 512:
                        raise RuntimeError(arch + " SDK port >= 512 B")
        system = vendor(rv, flags, args.wch, "system_ch32v00x.c")
        core = vendor(rv, flags, args.wch, "core_riscv.c")
        rcc = vendor(rv, flags, args.wch, "ch32v00x_rcc.c")
        runtime = ["-lgcc"]
        if arch == "ec":
            helpers, _ = compile_one("ilp32e", rv, flags, "tests/rv32e/arithmetic.c")
            runtime = [helpers]

        for example in ["ch32v003", "ch32v003_lowpower"]:
            app, _ = compile_one(arch + "-" + example, rv, flags + modes["tickless"],
                                 "examples/" + example + "/main.c")
            if example.endswith("_lowpower"):
                compile_one(arch + "-quiet", rv, flags + modes["tickless"] +
                            ["-DDEMO_LED_DEBUG_ENABLE=0", "-DDEMO_MARKER_ENABLE=0",
                             "-DMOTE_QUEUE=4", "-DMOTE_SLOTS=1", "-DMOTE_MAIL=0"],
                            "examples/" + example + "/main.c")
            objects = [out / f"sdk-{arch}-tickless-mote.o", out / f"sdk-{arch}-tickless-mote_port.o",
                       app, system, core, rcc]
            roots = ["-Wl,-e,main,--gc-sections,-u,SysTick_Handler"]
            if example == "ch32v003":
                roots.append("-Wl,-u,USART1_IRQHandler")
            link("sdk-" + arch + "-" + example, rv, flags, objects, roots, runtime)

if shutil.which("qemu-system-arm"):
    smoke()
else:
    raise RuntimeError("QEMU unavailable")
