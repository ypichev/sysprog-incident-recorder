"""Пам'ять за складовими: python tools/sizes.py файл.map ... (карти збірки компонувальника)"""
import pathlib, re, sys

GROUPS = [("App", r"[/\\]App_"), ("FreeRTOS", r"Middlewares_FreeRTOS"), ("QP/C", r"Middlewares_qpc"), ("HAL", r"Drivers_HAL")]


def sizes(path):
    text = open(path, encoding="utf-8", errors="replace").read().split("Linker script and memory map")[1]
    text = re.sub(r"\n (\.\S+|COMMON)\n\s+0x", r"\n \1 0x", text)
    rows = [(int(a, 16), int(n, 16), o) for a, n, o in re.findall(r"^ \S+[ \t]+0x([0-9a-f]+)[ \t]+0x([0-9a-f]+)[ \t]*(.*)$", text, re.M)]
    rows = sorted(r for r in rows if r[1] and (0x08000000 <= r[0] < 0x08008000 or 0x20000000 <= r[0] < 0x20003000))
    res = {}
    for i, (a, n, obj) in enumerate(rows):
        if i + 1 < len(rows): n = min(n, rows[i + 1][0] - a)
        mem = "RAM" if a >= 0x20000000 else "FLASH"
        g = next((k for k, r in GROUPS if re.search(r, obj)), "бібліотека C та старт")
        res.setdefault(g, {"FLASH": 0, "RAM": 0})[mem] += n
    return res


if __name__ == "__main__":
    for p in sys.argv[1:]:
        print(pathlib.Path(p).stem)
        for g, v in sizes(p).items(): print(f"  {g:<24}FLASH {v['FLASH']:>6}   RAM {v['RAM']:>6}")
        print(f"  {'разом':<24}FLASH {sum(v['FLASH'] for v in sizes(p).values()):>6}   RAM {sum(v['RAM'] for v in sizes(p).values()):>6}")
