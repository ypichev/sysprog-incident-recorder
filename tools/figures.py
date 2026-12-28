"""Рисунки для звітів: python tools/figures.py
Хронології будуються із записів логічного аналізатора docs/captures/*.vcd та команди TRACE,
діаграми станів описані нижче як дані. Результат: docs/statecharts/*.svg, docs/captures/*.svg"""
import html, pathlib, re

DOCS = pathlib.Path(__file__).resolve().parent.parent / "docs"
INK, LINE = "#1a1a1a", "#444"


class Svg:
    def __init__(s, w, h):
        s.w, s.h, s.o = w, h, []

    def add(s, x): s.o.append(x)

    def rect(s, x, y, w, h, fill="#fff", stroke=LINE, r=0, sw=1.2, dash=""):
        s.add(f'<rect x="{x:.1f}" y="{y:.1f}" width="{w:.1f}" height="{h:.1f}" rx="{r}" fill="{fill}" stroke="{stroke}" stroke-width="{sw}"' + (f' stroke-dasharray="{dash}"' if dash else "") + "/>")

    def text(s, x, y, t, size=12, anchor="start", bold=False, bg=False, fill=INK):
        if bg:
            w = len(t) * size * 0.53 + 6
            x0 = x - (w / 2 if anchor == "middle" else 3 if anchor == "start" else w - 3)
            s.add(f'<rect x="{x0:.1f}" y="{y-size+1:.1f}" width="{w:.1f}" height="{size+3}" fill="#fff"/>')
        s.add(f'<text x="{x:.1f}" y="{y:.1f}" font-size="{size}" text-anchor="{anchor}" fill="{fill}"' + (' font-weight="bold"' if bold else "") + f">{html.escape(t)}</text>")

    def path(s, pts, arrow=True, dash="", color=LINE, sw=1.3):
        d = "M" + " L".join(f"{x:.1f},{y:.1f}" for x, y in pts)
        s.add(f'<path d="{d}" fill="none" stroke="{color}" stroke-width="{sw}"' + (' marker-end="url(#a)"' if arrow else "") + (f' stroke-dasharray="{dash}"' if dash else "") + "/>")

    def save(s, p):
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {s.w} {s.h}" width="{s.w}" height="{s.h}" font-family="Arial, sans-serif">'
                     '<defs><marker id="a" markerWidth="9" markerHeight="8" refX="8" refY="4" orient="auto"><path d="M0,0 L9,4 L0,8 z" fill="#444"/></marker></defs>'
                     f'<rect width="{s.w}" height="{s.h}" fill="#fff"/>' + "".join(s.o) + "</svg>\n", encoding="utf-8")


def chart(name, title, w, h, states, arrows, dots, notes=()):
    """states: (ім'я, x, y, w, h, рядки, суперстан?); arrows: (точки, [(x, y, текст, anchor)]); dots: точки"""
    g = Svg(w, h)
    g.text(14, 22, title, 15, bold=True)
    for n, x, y, sw, sh, lines, sup in states:
        g.rect(x, y, sw, sh, "#f3f6fa" if sup else "#fff", r=12, sw=1.6)
        g.path([(x, y + 24), (x + sw, y + 24)], arrow=False, sw=1)
        g.text(x + 12, y + 17, n, 13, bold=True)
        for i, l in enumerate(lines): g.text(x + 10, y + 41 + 16 * i, l, 11)
    for pts, labels in arrows:
        g.path(pts)
        for x, y, t, a in labels: g.text(x, y, t, 11, a, bg=True)
    for pts in dots:
        g.add(f'<circle cx="{pts[0][0]}" cy="{pts[0][1]}" r="5" fill="{INK}"/>'); g.path(pts)
    for i, n in enumerate(notes): g.text(14, h - 10 - 15 * (len(notes) - 1 - i), n, 11)
    g.save(DOCS / "statecharts" / f"{name}.svg")


def statecharts():
    chart("bus", "Bus: єдиний власник I²C (пріоритет 6)", 920, 480, [
        ("idle", 30, 70, 260, 110, ["entry / recall(wait)", "BUS_REQ [старт не вдався, hard < 3] /", "   BUS_DONE(помилка), recall(wait)"], 0),
        ("busy", 620, 70, 280, 110, ["entry / te := 11 тіків", "exit / зупинити te", "BUS_REQ / defer(wait), 6 місць"], 0),
        ("fault", 290, 310, 350, 110, ["entry / te := 100 мс, recall(wait),", "   одне повідомлення EVT → Console", "exit / зупинити te", "BUS_REQ / BUS_DONE(помилка) одразу"], 0)],
        [([(290, 90), (620, 90)], [(455, 84, "BUS_REQ [старт вдався] / запит → cur", "middle")]),
         ([(620, 130), (290, 130)], [(455, 124, "BUS_OK / BUS_DONE(успіх), hard := 0", "middle")]),
         ([(620, 165), (290, 165)], [(455, 159, "BUS_ERR | TICK [hard < 3] / BUS_DONE(помилка)", "middle")]),
         ([(740, 180), (740, 360), (640, 360)], [(748, 260, "TICK [++hard ≥ 3] /", "start"), (748, 276, "bus_recover", "start")]),
         ([(80, 180), (80, 390), (290, 390)], [(14, 285, "BUS_REQ [старт не", "start"), (14, 301, "вдався, ++hard ≥ 3]", "start")]),
         ([(400, 310), (400, 225), (220, 225), (220, 180)], [(310, 219, "TICK / bus_recover, hard := 2", "start")])],
        [[(60, 45), (60, 70)]], ["Ігнорується в idle: запізнілі BUS_OK, BUS_ERR, TICK (доходять до QHsm_top)."])
    chart("sensor", "Sensor: акселерометр кожні 10 мс, світло кожні 100 мс (пріоритет 5)", 920, 560, [
        ("watching", 20, 40, 880, 460, ["LIGHT / виміряти світло; [поріг профілю] INCIDENT(LIGHT) → Controller"], 1),
        ("starting", 60, 120, 340, 118, ["entry / step := 0, wait := false", "TICK [!wait] / BUS_REQ (крок 0)", "Кроки: WHO_AM_I, пробудження, перевірка", "BUS_DONE [успіх, step < 2] / наступний крок"], 0),
        ("active", 520, 120, 360, 145, ["entry / fails := 0; [був lost] INCIDENT(SENSOR_OK)", "TICK [!wait] / BUS_REQ: 6 байтів прискорення", "TICK [wait] / пропуск циклу", "BUS_DONE [успіх] / у вікно; [удар] INCIDENT(SHOCK)", "BUS_DONE [помилка, fails < 3] / ++fails"], 0),
        ("lost", 300, 370, 340, 95, ["entry / skip := 0; [уперше] INCIDENT(SENSOR_LOST)", "TICK [++skip < 10] / чекати"], 0)],
        [([(400, 150), (520, 150)], [(460, 143, "BUS_DONE [крок 3]", "middle")]),
         ([(700, 265), (700, 415), (640, 415)], [(708, 330, "BUS_DONE [помилка,", "start"), (708, 346, "fails = 3]", "start")]),
         ([(170, 235), (170, 430), (300, 430)], [(100, 335, "BUS_DONE [помилка]", "start")]),
         ([(360, 370), (360, 235)], [(368, 300, "TICK [skip = 10], тобто 100 мс", "start")])],
        [[(90, 95), (90, 120)]], ["Запуск і зупинка: часові події te (10 мс) та light (100 мс) періодичні, заведені в початковому переході.",
                                  "Відповідь BUS_DONE, що запізнилась, у стані lost ігнорується."])
    chart("controller", "Controller: реакція на події та нагляд за операцією C (пріоритет 4)", 920, 500, [
        ("on", 20, 40, 880, 400, ["INCIDENT / LOG → Logger, EVT → Console        OP_DONE / ++late (відповідь скасованого завдання)", "WORK, ECHO, FLOOD / лише для експериментів"], 1),
        ("idle", 60, 150, 260, 95, ["OP_DONE → оброблює on (ігнорується)"], 0),
        ("capturing", 540, 150, 340, 175, ["entry / ++job, again := false, te := 1 с,", "   OP_START(job) → Capture", "exit / зупинити te", "BUTTON / реакція, LOG, again := true", "CAPTURE / again := true", "OP_DONE [чужий job] → оброблює on"], 0)],
        [([(320, 175), (540, 175)], [(430, 169, "BUTTON / реакція, LOG", "middle")]),
         ([(320, 200), (540, 200)], [(430, 194, "CAPTURE | INCIDENT(SHOCK)", "middle")]),
         ([(540, 235), (320, 235)], [(430, 229, "OP_DONE [свій job] / LOG(спектр)", "middle")]),
         ([(540, 300), (190, 300), (190, 245)], [(365, 294, "OP_TIMEOUT / OP_CANCEL → Capture", "middle")]),
         ([(760, 325), (760, 385), (640, 385), (640, 325)], [(700, 402, "OP_DONE [свій job і again або S3] / LOG", "middle")])],
        [[(90, 125), (90, 150)]], ["Запізнілий результат не приймається за новий: у capturing порівнюється номер job, в idle подію рахує суперстан on."])
    chart("capture", "Capture: операція C короткими кроками (пріоритет 1)", 920, 260, [
        ("idle", 30, 80, 300, 110, ["OP_STEP / queued := false (зайвий крок)", "OP_CANCEL / нічого скасовувати,", "   записати запізнення"], 0),
        ("running", 560, 80, 330, 130, ["entry / знімок вікна, OP_STEP собі", "OP_STEP [bin < 192] / 4 частоти, OP_STEP собі", "exit / службовий пін OP := 0"], 0)],
        [([(330, 105), (560, 105)], [(445, 99, "OP_START / запам'ятати job", "middle")]),
         ([(560, 145), (330, 145)], [(445, 139, "OP_STEP [bin = 192] / OP_DONE", "middle")]),
         ([(560, 180), (330, 180)], [(445, 174, "OP_CANCEL / зупинитись", "middle")])],
        [[(60, 55), (60, 80)]])
    chart("logger", "Logger: журнал у NVRAM з перевіркою (пріоритет 2)", 920, 440, [
        ("idle", 30, 90, 250, 90, ["entry / recall(wait)"], 0),
        ("storing", 400, 45, 500, 360, ["LOG [є місце] / defer(wait), 8 місць", "LOG [місця немає] / ++log_lost"], 1),
        ("writing", 440, 130, 420, 75, ["entry / BUS_REQ: запис 8 байтів у комірку seq mod 5"], 0),
        ("verifying", 440, 295, 420, 75, ["entry / BUS_REQ: читання 8 байтів назад"], 0)],
        [([(280, 145), (440, 145)], [(362, 122, "LOG / CRC,", "middle"), (362, 137, "tries := 0", "middle")]),
         ([(540, 205), (540, 295)], [(532, 245, "BUS_DONE [успіх]", "end")]),
         ([(650, 295), (650, 205)], [(658, 240, "BUS_DONE [помилка або", "start"), (658, 256, "дані інші, ++tries < 3]", "start")]),
         ([(440, 335), (100, 335), (100, 180)], [(270, 328, "BUS_DONE [дані збіглись] / ++logs", "middle"), (270, 352, "[++tries = 3] / ++log_lost", "middle")]),
         ([(440, 185), (280, 168)], [(350, 195, "[++tries = 3]", "middle")]),
         ([(860, 150), (885, 150), (885, 190), (860, 190)], [(880, 222, "BUS_DONE [помилка, ++tries < 3]", "end")])],
        [[(60, 65), (60, 90)]])
    chart("console", "Console: єдиний власник UART (пріоритет 3)", 920, 520, [
        ("on", 20, 40, 880, 440, ["EVT [у буфері ≥ 160 байтів] / надрукувати рядок        EVT [місця немає] / ++lost_lines"], 1),
        ("ready", 60, 130, 330, 110, ["entry / NEXT собі", "RX | NEXT | TXWAIT / одна команда за крок", "[мало місця] / tx := 2 мс (TXWAIT)"], 0),
        ("reporting", 540, 110, 340, 95, ["entry / NEXT собі", "NEXT | TXWAIT / один рядок звіту за крок", "RX / символи чекають у кільці"], 0),
        ("listing", 60, 350, 330, 95, ["entry / BUS_REQ: перший запис журналу", "BUS_DONE [є ще] / рядок REC, BUS_REQ", "RX / символи чекають у кільці"], 0),
        ("testing", 540, 350, 340, 95, ["entry / te := 7 або 500 мс;  exit / зупинити te", "TICK [n > 0] / зайняти CPU на 25 мс", "RX / символи чекають у кільці"], 0)],
        [([(390, 150), (540, 150)], [(465, 144, "REPORT, TASKS…", "middle")]),
         ([(540, 185), (390, 185)], [(465, 179, "рядки скінчились", "middle")]),
         ([(150, 240), (150, 350)], [(142, 300, "LOG", "end")]),
         ([(280, 350), (280, 240)], [(288, 300, "BUS_DONE [5-й запис]", "start")]),
         ([(390, 225), (460, 225), (460, 400), (540, 400)], [(466, 320, "TEST", "start")]),
         ([(760, 350), (760, 205)], [(768, 285, "TICK [n = 0]", "start")])],
        [[(90, 105), (90, 130)]])


def boxes(path, w, h, title, nodes, links):
    g = Svg(w, h); g.text(14, 22, title, 15, bold=True)
    for pts, labels in links:
        g.path(pts)
        for x, y, t, a in labels: g.text(x, y, t, 11, a, bg=True)
    for n, sub, x, y, bw, bh, fill in nodes:
        g.rect(x, y, bw, bh, fill, r=6, sw=1.5); g.text(x + bw / 2, y + 20, n, 13, "middle", True)
        for i, l in enumerate(sub): g.text(x + bw / 2, y + 36 + 14 * i, l, 10.5, "middle")
    g.save(path)


ISR, TASK, RES = "#fff3dc", "#e8f1fb", "#eeeeee"


def structure():
    boxes(DOCS / "statecharts" / "lab4-tasks.svg", 920, 500, "ЛР4: задачі FreeRTOS і механізми взаємодії", [
        ("EXTI (кнопка)", ["фіксує час"], 20, 60, 150, 50, ISR), ("USART2 RX", ["фіксує час рядка"], 20, 270, 150, 50, ISR), ("I2C1", ["кінець передачі"], 740, 410, 160, 50, ISR),
        ("event", ["пріоритет 5", "реакція на кнопку"], 260, 50, 150, 68, TASK), ("op", ["пріоритет 1", "спектр (операція C)"], 560, 50, 160, 68, TASK),
        ("sensor", ["пріоритет 4", "кожні 10 мс"], 260, 160, 150, 68, TASK), ("cmd", ["пріоритет 3", "команди та звіти"], 260, 262, 150, 68, TASK), ("logger", ["пріоритет 2", "запис у NVRAM"], 560, 262, 160, 68, TASK),
        ("I²C: MPU-6050, DS1307", ["busMutex"], 400, 410, 240, 50, RES), ("UART (рядок)", ["uartMutex"], 20, 410, 200, 50, RES)],
        [([(170, 85), (260, 85)], [(215, 79, "notify", "middle")]), ([(410, 80), (560, 80)], [(485, 74, "notify: старт", "middle")]),
         ([(410, 175), (480, 175), (480, 105), (560, 105)], [(485, 146, "notify: удар", "start")]),
         ([(170, 295), (260, 295)], [(215, 289, "stream buffer", "middle")]),
         ([(690, 118), (690, 262)], [(696, 180, "qLog", "start")]),
         ([(410, 205), (600, 205), (600, 262)], [(505, 199, "qLog (8 записів)", "middle")]),
         ([(330, 228), (330, 250), (440, 250), (440, 410)], [(446, 350, "м'ютекс", "start")]), ([(600, 330), (600, 410)], [(606, 372, "м'ютекс", "start")]),
         ([(300, 330), (300, 385), (150, 385), (150, 410)], [(225, 379, "м'ютекс", "middle")]),
         ([(740, 435), (640, 435)], [(690, 429, "notify[1]", "middle")])])
    boxes(DOCS / "statecharts" / "lab5-aos.svg", 920, 560, "ЛР5: активні об'єкти й події", [
        ("EXTI (кнопка)", ["bsp.c"], 20, 60, 140, 46, ISR), ("USART2 RX", ["bsp.c, кільце 128 Б"], 20, 400, 140, 46, ISR), ("I2C1", ["board.c"], 760, 480, 140, 46, ISR),
        ("Controller", ["пріоритет 4"], 270, 55, 160, 56, TASK), ("Capture", ["пріоритет 1"], 640, 55, 160, 56, TASK), ("Sensor", ["пріоритет 5"], 270, 230, 160, 56, TASK),
        ("Logger", ["пріоритет 2"], 640, 230, 160, 56, TASK), ("Console", ["пріоритет 3, власник UART"], 250, 395, 200, 56, TASK), ("Bus", ["пріоритет 6, власник I²C"], 560, 395, 200, 56, "#d9ead3")],
        [([(160, 83), (270, 83)], [(215, 77, "BUTTON", "middle")]), ([(430, 70), (640, 70)], [(535, 64, "OP_START, OP_CANCEL", "middle")]), ([(640, 98), (430, 98)], [(535, 92, "OP_DONE", "middle")]),
         ([(350, 230), (350, 111)], [(356, 170, "INCIDENT", "start")]), ([(410, 111), (410, 180), (690, 180), (690, 230)], [(550, 174, "LOG", "middle")]),
         ([(290, 111), (290, 150), (215, 150), (215, 410), (250, 410)], [(209, 300, "EVT", "end")]),
         ([(430, 250), (590, 250), (590, 395)], [(510, 244, "BUS_REQ", "middle")]), ([(565, 395), (565, 272), (430, 272)], [(497, 286, "BUS_DONE", "middle")]),
         ([(700, 286), (700, 395)], [(694, 340, "BUS_REQ", "end")]), ([(735, 395), (735, 286)], [(741, 340, "BUS_DONE", "start")]),
         ([(450, 410), (560, 410)], [(505, 404, "BUS_REQ", "middle")]), ([(560, 438), (450, 438)], [(505, 453, "BUS_DONE, EVT", "middle")]),
         ([(160, 430), (250, 430)], [(205, 445, "RX", "middle")]), ([(760, 500), (660, 500), (660, 451)], [(655, 494, "BUS_OK, BUS_ERR", "end")]),
         ([(720, 111), (720, 135), (850, 135), (850, 83), (800, 83)], [(785, 150, "OP_STEP собі", "middle")])])


def read_vcd(p):
    names, val, out, t = {}, {}, [], 0
    for l in p.read_text().split("\n"):
        m = re.match(r"\$var wire 1 (\S) (\w+)", l)
        if m: names[m[1]] = m[2]
        elif l.startswith("#"):
            t = int(l[1:]) / 10000
        elif l and l[0] in "01" and l[1:] in names:
            val[names[l[1:]]] = int(l[0])
            if len(val) == 8:
                if out and out[-1][0] == t: out[-1] = (t, dict(val))
                else: out.append((t, dict(val)))
    return out


def timeline(src, dst, title, t0, t1, tasks):
    ev = read_vcd(DOCS / "captures" / src); W, X = 920, 150; k = (W - X - 15) / (t1 - t0)
    ch = [("EVENT", "кнопка: вхід в ISR"), ("REACT", "реакція"), ("SENSOR", "опитування сенсора"), ("OP", "операція C")]
    H = 56 + 30 * len(ch) + (22 * len(tasks) + 24 if tasks else 0) + 26
    g = Svg(W, H); g.text(12, 20, title, 14, bold=True); y = 40
    end = lambda i: ev[i + 1][0] if i + 1 < len(ev) else 1e9
    for c, n in ch:
        g.text(X - 8, y + 17, n, 11, "end"); pts = []
        for i, (t, v) in enumerate(ev):
            a, b = max(t, t0), min(end(i), t1)
            if a < b:
                yy = y + 3 if v[c] else y + 21
                pts += [(X + (a - t0) * k, yy), (X + (b - t0) * k, yy)]
                if v[c] and (b - a) * k < 1.2: g.add(f'<rect x="{X+(a-t0)*k-0.6:.1f}" y="{y+3}" width="1.8" height="18" fill="#c0392b"/>')
        g.path(pts, arrow=False, color="#1f4e79", sw=1.2); y += 30
    if tasks:
        y += 10; g.text(12, y + 4, "Задача, що виконується (піни PRIO0–PRIO2)", 11, bold=True); y += 12
        colors = ["#bbbbbb", "#7fb3d5", "#82c99a", "#f0b86e", "#c39bd3", "#e59866", "#e74c3c"]
        for p, n in tasks:
            g.text(X - 8, y + 13, f"{n} ({p})", 11, "end"); g.path([(X, y + 18), (W - 15, y + 18)], arrow=False, color="#ddd", sw=.6)
            for i, (t, v) in enumerate(ev):
                a, b = max(t, t0), min(end(i), t1)
                if a < b and v["PRIO0"] + 2 * v["PRIO1"] + 4 * v["PRIO2"] == p:
                    g.add(f'<rect x="{X+(a-t0)*k:.1f}" y="{y+2}" width="{max((b-a)*k,.8):.1f}" height="15" fill="{colors[p]}"/>')
            y += 22
    y += 6; step = next(s for s in (1, 2, 5, 10, 20, 50) if (t1 - t0) / s <= 13); t = -(-t0 // step) * step
    while t <= t1:
        x = X + (t - t0) * k; g.path([(x, 34), (x, y)], arrow=False, color="#e5e5e5", sw=.6); g.text(x, y + 12, f"{t:g}", 10, "middle"); t += step
    g.text(W - 12, y + 26, "мс від початку фрагмента", 10, "end"); g.h = y + 32; g.save(DOCS / "captures" / dst)


def sequence():
    """Фрагмент S3 з команди TRACE прошивки ЛР5: час і порядок узято з логу, назви подій з коду."""
    log = (DOCS / "metrics" / "lab5.log").read_text(encoding="utf-8")
    sw = [(int(a), int(b)) for a, b in re.findall(r"SW t_us=(\d+) task=(\d)", log)]
    sw = [s for s in sw if s[0] < 10300]
    col = {0: 70, 6: 200, 5: 325, 4: 450, 3: 575, 2: 700, 1: 830}; nm = {0: "переривання", 6: "Bus (6)", 5: "Sensor (5)", 4: "Controller (4)", 3: "Console (3)", 2: "Logger (2)", 1: "Capture (1)"}
    Y = lambda t: 85 + t * 0.082
    g = Svg(920, 965); g.text(14, 22, "ЛР5, сценарій S3: кнопка під час операції C (час із TRACE, мкс)", 15, bold=True)
    for p, x in col.items():
        g.rect(x - 52, 36, 104, 26, ISR if p == 0 else TASK, r=4); g.text(x, 53, nm[p], 11.5, "middle", True); g.path([(x, 62), (x, 945)], arrow=False, dash="4 4", color="#999", sw=.8)
    for i, (t, p) in enumerate(sw):
        e = sw[i + 1][0] if i + 1 < len(sw) else 10300
        if p in col: g.rect(col[p] - 6, Y(t), 12, max(Y(e) - Y(t), 2), "#9cc3e6" if p > 1 else "#c8e6c9", sw=.8)
        g.text(14, Y(t) + 4, str(t), 9, fill="#666")
    msg = lambda a, b, t, s, dx=0: (g.path([(col[a] + (7 if col[b] > col[a] else -7), Y(t)), (col[b] + (-7 if col[b] > col[a] else 7), Y(t))]), g.text((col[a] + col[b]) / 2 + dx, Y(t) - 4, s, 10.5, "middle", bg=True))
    at = [t for t, p in sw]
    msg(0, 4, at[0], "BUTTON"); msg(4, 2, at[1], "LOG"); msg(2, 6, at[2], "BUS_REQ (запис)"); msg(0, 6, at[5], "BUS_OK"); msg(6, 2, at[6], "BUS_DONE"); msg(2, 6, at[7], "BUS_REQ (читання)")
    msg(0, 6, at[10], "BUS_OK"); msg(6, 2, at[11], "BUS_DONE"); msg(0, 5, at[13], "TICK 10 мс"); msg(5, 6, at[14], "BUS_REQ"); msg(0, 6, at[17], "BUS_OK"); msg(6, 5, at[18], "BUS_DONE"); msg(0, 3, at[19], "RX", 65)
    g.save(DOCS / "captures" / "lab5-sequence.svg")


if __name__ == "__main__":
    statecharts(); structure()
    L4 = [(5, "event"), (4, "sensor"), (3, "cmd"), (2, "logger"), (1, "op"), (0, "IDLE")]
    L5 = [(6, "Bus"), (5, "Sensor"), (4, "Controller"), (3, "Console"), (2, "Logger"), (1, "Capture"), (0, "IDLE")]
    timeline("lab3-S3.vcd", "lab3-S3.svg", "ЛР3, S3: поки триває операція C, сенсор не опитується, кнопка чекає", 0, 300, None)
    timeline("lab4-S3.vcd", "lab4-S3.svg", "ЛР4, S3: сенсор і кнопка витісняють операцію C", 0, 120, L4)
    timeline("lab4-S3.vcd", "lab4-S3-zoom.svg", "ЛР4, S3: момент натискання кнопки", 16, 40, L4)
    timeline("lab5-S3.vcd", "lab5-S3.svg", "ЛР5, S3: сенсор і кнопка витісняють операцію C", 0, 120, L5)
    timeline("lab5-S3.vcd", "lab5-S3-zoom.svg", "ЛР5, S3: момент натискання кнопки", 21, 37, L5)
    sequence()
    print("готово")
