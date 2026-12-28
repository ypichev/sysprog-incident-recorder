"""Markdown -> PDF без сторонніх бібліотек: python tools/md2pdf.py docs/lab4-report.md
Підтримує заголовки, таблиці, списки, код, зображення, посилання. PDF друкує Edge або Chrome."""
import html, os, pathlib, re, subprocess, sys, tempfile

CSS = """@page{size:A4;margin:18mm 16mm 18mm 20mm}
body{font:11pt/1.42 'Times New Roman',serif;color:#000}
h1{font-size:17pt;margin:0 0 8pt}h2{font-size:14pt;margin:16pt 0 6pt}h3{font-size:12pt;margin:12pt 0 4pt}h4{font-size:11pt;margin:8pt 0 3pt}
h1,h2,h3,h4{break-after:avoid}p{margin:0 0 6pt}ul,ol{margin:0 0 6pt;padding-left:18pt}li{margin-bottom:2pt}
table{border-collapse:collapse;width:100%;margin:4pt 0 9pt;font-size:9pt;line-height:1.25}
th,td{border:.6pt solid #555;padding:2.5pt 4pt;text-align:left;vertical-align:top}th{background:#eee}tr{break-inside:avoid}thead{break-after:avoid}
pre{font:8pt/1.25 Consolas,monospace;background:#f5f5f5;border:.5pt solid #ccc;padding:5pt;white-space:pre-wrap;break-inside:avoid}
code{font-family:Consolas,monospace;font-size:88%}img{max-width:100%;max-height:225mm;display:block;margin:4pt auto}
.title{height:245mm;display:flex;flex-direction:column;text-align:center;break-after:page}
.title .r{margin-left:auto;text-align:left;width:85mm}.title .c{margin:auto 0}.title p{margin:3pt 0}"""


def inline(s, base):
    codes = []
    s = re.sub(r"`([^`]+)`", lambda m: (codes.append(html.escape(m[1])), f"\0{len(codes)-1}\0")[1], s)
    s = html.escape(s, quote=False)
    s = re.sub(r"!\[([^\]]*)\]\(([^)]+)\)", lambda m: f'<img alt="{m[1]}" src="{(base / m[2]).resolve().as_uri()}">', s)
    s = re.sub(r"\[([^\]]+)\]\((https?://[^)]+)\)", r'<a href="\2">\1</a>', s)
    s = re.sub(r"\[([^\]]+)\]\([^)]+\)", r"\1", s)
    s = re.sub(r"\*\*(.+?)\*\*", r"<b>\1</b>", s)
    s = re.sub(r"(?<![\w*])\*([^*\s][^*]*)\*(?!\w)", r"<i>\1</i>", s)
    return re.sub(r"\0(\d+)\0", lambda m: f"<code>{codes[int(m[1])]}</code>", s)


def convert(text, base):
    out, L, i = [], text.split("\n"), 0
    while i < len(L):
        l = L[i]
        if l.startswith("```"):
            j = i + 1
            while not L[j].startswith("```"): j += 1
            out.append("<pre>" + html.escape("\n".join(L[i + 1:j])) + "</pre>"); i = j + 1; continue
        if l.startswith("<"):
            j = i
            while j < len(L) and L[j].strip(): j += 1
            out.append("\n".join(L[i:j])); i = j; continue
        m = re.match(r"(#{1,4}) (.*)", l)
        if m: out.append(f"<h{len(m[1])}>{inline(m[2], base)}</h{len(m[1])}>"); i += 1; continue
        if l.startswith("|") and i + 1 < len(L) and re.match(r"\|[-:| ]+\|$", L[i + 1]):
            cells = lambda r: [inline(c.strip().replace("\\|", "|"), base) for c in re.split(r"(?<!\\)\|", r.strip()[1:-1])]
            t = ["<table><thead><tr>" + "".join(f"<th>{c}</th>" for c in cells(l)) + "</tr></thead>"]; i += 2
            while i < len(L) and L[i].startswith("|"):
                t.append("<tr>" + "".join(f"<td>{c}</td>" for c in cells(L[i])) + "</tr>"); i += 1
            out.append("".join(t) + "</table>"); continue
        m = re.match(r"(- |\d+\. )", l)
        if m:
            tag = "ul" if m[1] == "- " else "ol"; items = []
            while i < len(L) and (re.match(r"(- |\d+\. )", L[i]) or (L[i].startswith("  ") and L[i].strip())):
                if L[i].startswith("  "): items[-1] += " " + L[i].strip()
                else: items.append(re.sub(r"^(- |\d+\. )", "", L[i]))
                i += 1
            out.append(f"<{tag}>" + "".join(f"<li>{inline(x, base)}</li>" for x in items) + f"</{tag}>"); continue
        if not l.strip(): i += 1; continue
        p = []
        while i < len(L) and L[i].strip() and not re.match(r"(#{1,4} |\||```|- |\d+\. |<)", L[i]): p.append(L[i]); i += 1
        if not p: p = [l]; i += 1
        out.append(f"<p>{inline(' '.join(p), base)}</p>")
    return "\n".join(out)


def main():
    exe = next((e for e in (os.environ.get("BROWSER_EXE", ""), r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe",
        r"C:\Program Files\Google\Chrome\Application\chrome.exe", "/usr/bin/chromium", "/usr/bin/google-chrome") if e and os.path.exists(e)), None)
    if not exe: sys.exit("Не знайдено Edge або Chrome; задайте BROWSER_EXE")
    for a in sys.argv[1:]:
        src = pathlib.Path(a).resolve(); pdf = src.with_suffix(".pdf")
        page = f'<!DOCTYPE html><html lang="uk"><meta charset="utf-8"><title>{src.stem}</title><style>{CSS}</style><body>{convert(src.read_text(encoding="utf-8"), src.parent)}</body></html>'
        with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
            h = pathlib.Path(d) / "page.html"; h.write_text(page, encoding="utf-8")
            subprocess.run([exe, "--headless=new", "--disable-gpu", f"--user-data-dir={d}/profile", "--no-pdf-header-footer",
                            f"--print-to-pdf={pdf}", h.as_uri()], check=True, capture_output=True, timeout=90)
        print(pdf.name, pdf.stat().st_size, "байт")


if __name__ == "__main__":
    main()
