# -*- coding: utf-8 -*-
import docx
from docx.oxml.ns import qn
d = docx.Document('BaoCao_DATN_112_ChinhSua.docx')
body = d.element.body
out = []
for i, el in enumerate(body):
    tag = el.tag.split('}')[1]
    if tag == 'p':
        cols = set()
        for r in el.iter(qn('w:r')):
            c = r.find(qn('w:rPr'))
            col = c.find(qn('w:color')) if c is not None else None
            cols.add(col.get(qn('w:val')) if col is not None else 'N')
        pic = 'PIC ' if el.find('.//' + qn('w:drawing')) is not None else ''
        txt = ''.join(t.text or '' for t in el.iter(qn('w:t')))
        mk = ''.join(sorted({'G' if c == '00B050' else 'R' if c == 'FF0000' else 'n' for c in cols}))
        out.append('%d P[%s] %s%s' % (i, mk, pic, txt[:70]))
    elif tag == 'tbl':
        out.append('%d TBL rows=%d' % (i, len(el.findall(qn('w:tr')))))
    else:
        out.append('%d %s' % (i, tag))
open('tmp/outline.txt', 'w', encoding='utf-8').write('\n'.join(out))
