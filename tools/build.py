"""Збірка прошивок без make: python tools/build.py lab3 lab4 lab5
Компілятор: arm-none-eabi-gcc у PATH або шлях до bin у змінній ARM_GCC_BIN.
Додаткові макроси для експериментів: -D NAME=VALUE, ім'я збірки: --name."""
import argparse, concurrent.futures as cf, os, pathlib, re, subprocess, sys
FW = pathlib.Path(__file__).resolve().parent.parent / "firmware"
VERSION = "2b7ec8d"
BIN = os.environ.get("ARM_GCC_BIN", "")
def tool(n): return os.path.join(BIN, "arm-none-eabi-" + n)
HAL = [f"Drivers/HAL/Src/stm32c0xx_{m}.c" for m in
  "hal hal_cortex hal_rcc hal_rcc_ex hal_gpio hal_dma hal_exti hal_i2c hal_i2c_ex hal_uart hal_uart_ex hal_adc hal_adc_ex hal_flash hal_pwr hal_pwr_ex".split()]
R = "Middlewares/FreeRTOS/"; Q = "Middlewares/qpc/"
RTOS = [R + f for f in ("tasks.c", "queue.c", "list.c", "stream_buffer.c", "portable/ARM_CM0/port.c", "portable/ARM_CM0/portasm.c", "portable/ARM_CM0/sim_mask.c")]
QP = [Q + "src/qf/" + f + ".c" for f in "qep_hsm qep_msm qf_act qf_defer qf_dyn qf_mem qf_ps qf_qact qf_qeq qf_qmact qf_time".split()] + [Q + "ports/freertos/qf_port.c"]
COMMON = [f"App/common/{p.name}" for p in sorted((FW / "App/common").glob("*.c"))]
def app(d): return [f"App/{d}/{p.name}" for p in sorted((FW / "App" / d).glob("*.c"))]
TARGETS = {
  "lab3": (lambda: COMMON + app("lab3"), []),
  "lab4": (lambda: COMMON + app("lab4"), RTOS + [R + "portable/MemMang/heap_4.c"]),
  "lab5": (lambda: COMMON + app("lab5"), RTOS + QP),
  "check": (lambda: ["Diag/check_main.c"], RTOS + QP),
  "i2c": (lambda: ["Diag/i2c_diag2.c"], []),
}
MCU = ["-mcpu=cortex-m0plus", "-mthumb"]
SYS = ["Drivers/HAL/Inc", "Drivers/CMSIS/Device", "Drivers/CMSIS/Core", R + "include", R + "portable/ARM_CM0", Q + "include", Q + "ports/freertos"]
def run(cmd):
    p = subprocess.run(cmd, cwd=FW, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if p.returncode: sys.exit(p.stdout + p.stderr)
    return p.stdout + p.stderr
def build(t, defs, name, ver):
    asrc, vendor = TARGETS[t]; asrc = asrc()
    inc = [f"-IApp/{t}"] if (FW / "App" / t).is_dir() else []
    inc += ["-IApp/common", "-IApp", "-IDiag", "-ICore"] + [x for s in SYS for x in ("-isystem", s)]
    cf_ = MCU + ["-std=gnu11", "-Os", "-g3", "-ffunction-sections", "-fdata-sections", "-fstack-usage",
      "-DUSE_HAL_DRIVER", "-DSTM32C031xx", f'-DFW_VERSION="{ver}"', f"-DLAB_{t.upper()}=1"] + ["-D" + d for d in defs] + inc
    b = FW / "build" / name; b.mkdir(parents=True, exist_ok=True)
    jobs = [(s, cf_ + (["-Wall", "-Wextra", "-Werror"] if s in asrc else ["-w"])) for s in asrc + HAL + vendor + ["Core/system_stm32c0xx.c"]]
    jobs.append(("Core/startup_stm32c031xx.s", MCU))
    objs = []
    def one(j):
        s, fl = j; o = f"build/{name}/" + re.sub(r"[/\\]", "_", s) + ".o"
        objs.append(o); run([tool("gcc"), *fl, "-c", s, "-o", o])
    with cf.ThreadPoolExecutor() as ex: list(ex.map(one, jobs))
    out = f"build/{name}/{name}"
    log = run([tool("gcc"), *sorted(objs), *MCU, "-specs=nano.specs", "-specs=nosys.specs", "-TCore/STM32C031C6Tx_FLASH.ld",
      "-Wl,--gc-sections", f"-Wl,-Map={out}.map,--cref", "-Wl,--print-memory-usage", "-Wl,--no-warn-rwx-segments", "-o", out + ".elf"])
    run([tool("objcopy"), "-O", "ihex", out + ".elf", out + ".hex"])
    print(f"== {name}"); print("\n".join(l for l in log.splitlines() if re.search(r"FLASH:|RAM:", l))); print(run([tool("size"), out + ".elf"]).strip())
ap = argparse.ArgumentParser(); ap.add_argument("targets", nargs="+", choices=TARGETS); ap.add_argument("-D", action="append", default=[]); ap.add_argument("--name"); ap.add_argument("--ver")
a = ap.parse_args()
for t in a.targets: build(t, a.D, a.name or t, a.ver or VERSION)
