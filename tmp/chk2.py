import docx, re
from lxml import etree
d = docx.Document('BaoCao_DATN_112.docx')
P = d.paragraphs
OUT = open('tmp/chk2.txt', 'w', encoding='utf-8')


def show(el, n=2200):
    s = etree.tostring(el, pretty_print=True).decode()
    s = re.sub(r' xmlns:\w+="[^"]+"', '', s)
    OUT.write(s[:n] + '\n-----\n')


for i in (481, 482, 487, 498, 508, 510, 525, 486):
    OUT.write(str(i) + '\n')
    show(P[i]._p)
OUT.write('TABLE T37\n')
show(d.tables[37]._tbl, 4500)
