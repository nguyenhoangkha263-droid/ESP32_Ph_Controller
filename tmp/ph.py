# -*- coding: utf-8 -*-
import re, docx
from docx.oxml.ns import qn
d = docx.Document('BaoCao_DATN_112_ChinhSua.docx')
def live(el):
    out = []
    for rr in el.iter(qn('w:r')):
        c = rr.find(qn('w:rPr'))
        if c is not None and c.find(qn('w:strike')) is not None:
            continue
        for t in rr.findall(qn('w:t')):
            out.append(t.text or '')
    return ''.join(out)
res = []
for i, p in enumerate(d.paragraphs):
    t = live(p._p)
    for m in re.finditer(r'\[(T[0-9]\.[0-9]+)[^\]]*\]?', t):
        res.append('P%d: %s' % (i, t[max(0, m.start()-60):m.end()+20]))
for ti, tb in enumerate(d.tables):
    for ri, row in enumerate(tb.rows):
        for ci, c in enumerate(row.cells):
            t = live(c._tc)
            for m in re.finditer(r'\[(T[0-9]\.[0-9]+)[^\]]*\]?', t):
                res.append('T%d r%d c%d: %s' % (ti, ri, ci, t[:120]))
open('tmp/ph.txt', 'w', encoding='utf-8').write('\n'.join(res))
print(len(res))
