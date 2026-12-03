# -*- coding: utf-8 -*-
import re, zipfile
import docx
from docx.oxml.ns import qn

OUT = 'BaoCao_DATN_112_ChinhSua.docx'
z = zipfile.ZipFile(OUT)
print('zip test:', z.testzip())
d = docx.Document(OUT)
body = d.element.body
g = r = 0
for rr in body.iter(qn('w:r')):
    c = rr.find(qn('w:rPr'))
    if c is not None:
        col = c.find(qn('w:color'))
        if col is not None:
            v = col.get(qn('w:val'))
            if v == '00B050': g += 1
            elif v == 'FF0000': r += 1
print('green runs', g, 'red runs', r)
print('inline pics', len(list(body.iter('{http://schemas.openxmlformats.org/drawingml/2006/wordprocessingml/2006/main}inline'))) if False else len(d.inline_shapes))
print('paras', len(d.paragraphs), 'tables', len(d.tables))

# stale mentions in non-red text
def live_text(p):
    out = []
    for rr in p.iter(qn('w:r')):
        c = rr.find(qn('w:rPr'))
        if c is not None and c.find(qn('w:strike')) is not None:
            continue
        for t in rr.findall(qn('w:t')):
            out.append(t.text or '')
    return ''.join(out)

pat = re.compile(r'cửa sổ (đọc|60)|60 giây|60 s\b|tmax|tmin|không cho hai bơm|xung|T4\.\d\d|T3\.\d\d|\(4\.[12]\)|Hình 4\.(8|9|1[01])|Hình 2\.9|Bảng 4\.[5-9]|Bảng 4\.1[01]')
for i, p in enumerate(d.paragraphs):
    t = live_text(p._p)
    m = pat.search(t)
    if m:
        print(i, m.group(0), '|', t[:170].replace('\n', ' '))
print('--- table cells')
for ti, tb in enumerate(d.tables):
    for ri, row in enumerate(tb.rows):
        for ci, c in enumerate(row.cells):
            t = live_text(c._tc)
            m = pat.search(t)
            if m:
                print('T%d r%d c%d' % (ti, ri, ci), m.group(0), '|', t[:120])
