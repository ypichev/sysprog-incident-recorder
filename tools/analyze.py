"""Розбір логів прошивки: python tools/analyze.py docs/metrics/lab4.log [ще логи]
Друкує таблицю STAT/COUNT за розділами логу. Рядки «### НАЗВА» у логах додав запис із
симулятора, решта тексту надрукована прошивкою. Модуль використовується й іншими скриптами."""
import re, sys


def parse(path):
    """{розділ: {'stat': {ім'я: {n,min,avg,max}}, 'count': {...}, 'window': {...},
    'task': {ім'я: {...}}, 'queue': {...}, 'text': рядки}}"""
    out, cur = {}, None
    for line in open(path, encoding="utf-8"):
        line = line.rstrip("\n")
        if line.startswith("### "):
            cur = out.setdefault(line[4:], {"stat": {}, "count": {}, "window": {}, "task": {}, "queue": {}, "text": []})
            continue
        if cur is None:
            continue
        cur["text"].append(line)
        kv = dict(re.findall(r"(\w+)=(\S+)", line))
        if line.startswith("STAT "):
            cur["stat"][kv["name"]] = {k.replace("_us", ""): int(v) for k, v in kv.items() if k != "name"}
        elif line.startswith("COUNT "):
            cur["count"] = kv
        elif line.startswith("WINDOW "):
            cur["window"] = {k: int(v) for k, v in kv.items()}
        elif line.startswith("TASK "):
            cur["task"][kv["name"]] = kv
        elif line.startswith(("QUEUE ", "POOL ", "DEFER ")) and len(line.split()) == 3:
            cur["queue"][" ".join(line.split()[:2])] = line.split("=")[1]
    return out


if __name__ == "__main__":
    for p in sys.argv[1:]:
        for name, s in parse(p).items():
            if not s["stat"]:
                continue
            print(f"\n{p} · {name}")
            print(f"{'метрика':<16}{'n':>7}{'min, мкс':>11}{'avg, мкс':>11}{'max, мкс':>11}")
            for k, v in s["stat"].items():
                print(f"{k:<16}{v['n']:>7}{v['min']:>11}{v['avg']:>11}{v['max']:>11}")
            print("  ".join(f"{k}={v}" for k, v in s["count"].items()))
            if s["task"]:
                print("  ".join(f"{k} {v['pct']}% (стек +{v['stack_free_words']})" for k, v in s["task"].items()))
