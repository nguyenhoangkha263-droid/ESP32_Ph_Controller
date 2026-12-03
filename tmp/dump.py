import docx,sys
d=docx.Document('BaoCao_DATN_112.docx')
out=open('tmp/docdump.txt','w',encoding='utf-8')
for i,p in enumerate(d.paragraphs):
    t=p.text.strip()
    has='IMG' if 'graphic' in p._p.xml else ''
    if t or has: out.write(f"{i} {p.style.name} | {t[:300]} {has}\n")
