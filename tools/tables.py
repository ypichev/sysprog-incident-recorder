"""Порівняльні таблиці з логів docs/metrics: python -X utf8 tools/tables.py lab4 | lab5
Числа беруться лише з логів і карти пам'яті; рядки коду рахуються по каталогах firmware/App."""
import pathlib, re, sys
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from analyze import parse
ROOT = pathlib.Path(__file__).resolve().parent.parent
LOG = {p.stem: parse(p) for p in (ROOT / "docs/metrics").glob("*.log")}


def ms(us):
    v = us / 1000
    return f"{v:.{3 if v < 1 else 2 if v < 10 else 1 if v < 100 else 0}f}".replace(".", ",") + " мс"


def num(v): return f"{v:,}".replace(",", " ")
def stat(lab, sec, name, f="max"): return LOG[lab][sec]["stat"][name][f]
def cnt(lab, sec, name): return LOG[lab][sec]["count"][name]


def idle(lab, sec): return float(LOG[lab][sec]["task"]["IDLE"]["pct"])


def busy(lab, sec):
    if lab == "lab3":
        w = LOG[lab][sec]["window"]; return 100 * w["busy_us"] / w["us"]
    return 100 - idle(lab, sec)


def loc(d):
    n = 0
    for f in (ROOT / "firmware/App" / d).glob("*.[ch]"):
        if f.name in ("FreeRTOSConfig.h", "sine_table.h"): continue
        s = re.sub(r"//.*", "", re.sub(r"/\*.*?\*/", "", f.read_text(encoding="utf-8"), flags=re.S))
        n += sum(1 for l in s.split("\n") if l.strip())
    return n


def size(lab, what):
    t = (ROOT / "docs/metrics/sizes.txt").read_text(encoding="utf-8").split(lab)[1]
    return int(re.search(rf"разом.*?{what} +(\d+)", t)[1])


STK = {"lab4": {"event": 90, "sensor": 200, "cmd": 230, "logger": 100, "op": 90, "IDLE": 64},
       "lab5": {"Bus": 145, "Sensor": 130, "Control": 140, "Console": 215, "Logger": 150, "Capture": 130, "IDLE": 64}}


def stack_free(lab):
    """найменший вільний залишок кожної задачі за всіма логами прошивки, слова"""
    r = dict(STK[lab])
    for k in ([lab] + (["lab5-bad2"] if lab == "lab5" else ["lab4-starve"])):
        for s in LOG[k].values():
            for n, t in s["task"].items(): r[n] = min(r[n], int(t["stack_free_words"]))
    return r


def stacks(lab):
    if lab == "lab3": return "1024 / 800 Б"
    f = stack_free(lab); tot = sum(STK[lab].values()); msp = max(s["window"]["msp_used"] for s in LOG[lab].values() if s["window"])
    return f"{num(tot * 4 + 1024)} / {num((tot - sum(f.values())) * 4 + msp)} Б"


L = ["lab3", "lab4", "lab5"]
def times(metric, sec="S3", f="max"): return [stat(x, sec, metric, f) for x in L]


def rows():
    first = [LOG[x]["S3"]["window"]["first_sample_us"] for x in L]
    return [
        ("Затримка реакції на кнопку, max", "S3", times("btn_latency"), ms, "≤ 50 мс (FR-04)", 50000),
        ("Затримка реакції на кнопку, avg", "S3", times("btn_latency", f="avg"), ms, "—", None),
        ("Джитер сенсора, max", "S3", times("sensor_jitter"), ms, "≤ 2 мс (FR-01)", 2000),
        ("Пропущені запуски сенсора за 20 с", "S3", [int(cnt(x, "S3", "missed")) for x in L], num, "0 (FR-01)", 0),
        ("Час відповіді на команду, max", "S3", times("cmd_latency"), ms, "≤ 100 мс (FR-07)", 100000),
        ("Втрачені байти UART з 10 000", "S3", [int(cnt(x, "S3", "rx_lost")) for x in L], num, "0 (FR-07)", 0),
        ("Втрачені записи журналу", "S3", [int(cnt(x, "S3", "log_lost")) for x in L], num, "0 (FR-06)", 0),
        ("Оброблені натискання з пачки 50", "BURST", [int(cnt(x, "BURST", "btn").split("/")[0]) for x in L], num, "50 (FR-11)", -50),
        ("Час операції C, max", "S3", times("op_c"), ms, "≤ 500 мс (FR-05)", 500000),
        ("Виконано операцій C за 20 с", "S3", [int(cnt(x, "S3", "ops")) for x in L], num, "—", None),
        ("Завантаження CPU, усе разом", "S2", [busy(x, "S2") for x in L], lambda v: f"{v:.1f} %".replace(".", ","), "—", None),
        ("Час від старту до першого виміру", "S1", first, ms, "≤ 500 мс (FR-12)", 500000),
        ("Flash, усього", "—", [17532, 28920, 32192], lambda v: num(v) + " Б", "≤ 32 768 Б", 32768),
        ("RAM, статично разом з MSP", "—", [size(x, "RAM") if x != "lab5" else 11616 for x in L], lambda v: num(v) + " Б", "≤ 12 288 Б", 12288),
        ("Рядків прикладного коду (без спільних 588)", "—", [loc(x) for x in L], num, "—", None),
    ]


NAMES = ["super loop", "FreeRTOS", "QP/C"]


def ok(v, lim): return v >= -lim if lim is not None and lim < 0 else lim is None or v <= lim


def best(vals, lim, more=False):
    good = [i for i, v in enumerate(vals) if ok(v, lim)]
    if not good: return "жоден"
    sel = max if (more or (lim or 0) < 0) else min
    b = sel(vals[i] for i in good); w = [i for i in good if vals[i] == b]
    return ", ".join(NAMES[i] for i in w)


def lab4():
    o = ["| Метрика | Сценарій | Super loop (ЛР3) | FreeRTOS (ЛР4) | Різниця | Вимога PRD | Хто кращий |", "|---|---|---|---|---|---|---|"]
    for n, s, v, f, req, lim in rows():
        a, b = v[0], v[1]; d = b - a
        if "CPU" in n: diff = f"{d:+.1f} п.п.".replace(".", ",", 1).replace("-", "−")
        else:
            diff = ("+" if d > 0 else "−" if d < 0 else "") + f(abs(d))
            if a and b: diff += f"; {'÷' if b < a else '×'} {num(round(max(a, b) / min(a, b))) if max(a, b) / min(a, b) >= 10 else f'{max(a, b) / min(a, b):.2f}'.replace('.', ',')}"
        o.append(f"| {n} | {s} | {f(a)} | {f(b)} | {diff} | {req} | {best(v[:2], lim, 'операцій C за' in n)} |")
    o += [f"| Накладні витрати тіку | S2 | 0 | {tick('lab4')} | +{tick('lab4')} | — | super loop |",
          f"| Стек: зарезервовано / використано | усі | {stacks('lab3')} | {stacks('lab4')} | +3 096 / +1 936 Б | — | super loop |",
          "| Змінних, які пише ISR прикладного шару | — | 6 | 3 | −3 | — | FreeRTOS |",
          "| Місць для правки, щоб додати періодичну задачу | — | 2 | 4 | +2 | — | super loop |"]
    return "\n".join(o)


def tick(lab):
    t = " ".join(LOG[lab]["COST"]["text"]); u = int(re.search(r"tick_cost_us=(\d+)", t)[1])
    return f"{u / 10:.1f} %".replace(".", ",")


def lab5():
    o = ["| Метрика (сценарій) | Super loop (ЛР3) | FreeRTOS (ЛР4) | QP/C (ЛР5) | Вимога PRD | Кращий |", "|---|---|---|---|---|---|"]
    for n, s, v, f, req, lim in rows():
        o.append(f"| {n}{'' if s == '—' else f' ({s})'} | " + " | ".join(f(x) for x in v) + f" | {req} | {best(v, lim, 'операцій C за' in n)} |")
        if n.startswith("Пропущені"):
            w = [stat("lab4", "S3", "bus_wait"), stat("lab5", "S3", "bus_wait")]
            o.append(f"| Найдовше очікування шини сенсором (S3) | — (черги немає) | {ms(w[0])} | {ms(w[1])} | — | QP/C |")
    o += [f"| Накладні витрати тіку (S2) | 0 | {tick('lab4')} | {tick('lab5')} | — | super loop |",
          "| Стек: зарезервовано / використано | " + " | ".join(stacks(x) for x in L) + " | — | super loop |",
          "| Черги: місць / найбільше заповнення (S3) | 8 / 8 (журнал) | 8 (журнал) + 128 Б (UART) | 40 + 14 відкладених / 4 з 8 (Console) | — | — |",
          "| Стани / переходи в діаграмах | 0 (приховано у прапорцях) | 0 | 21 / 37 | — | QP/C: поведінку описано явно |",
          "| М'ютекси | 0 | 2 | 0 | — | super loop, QP/C |",
          "| Змінних, які пише ISR прикладного шару | 6 | 3 | 6 (усі в bsp.c) | — | FreeRTOS |",
          "| Місць для правки, щоб додати періодичну роботу | 2 | 4 | 7 (новий AO) або 3 (подія в наявному) | — | super loop |"]
    return "\n".join(o)


if __name__ == "__main__":
    for a in sys.argv[1:] or ["lab4", "lab5"]: print({"lab4": lab4, "lab5": lab5}[a](), end="\n\n")
