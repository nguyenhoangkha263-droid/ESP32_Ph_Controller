import docx
d=docx.Document('BaoCao_DATN_112.docx')
out=open('tmp/tabdump.txt','w',encoding='utf-8')
body=d.element.body
# map table -> preceding caption
ti=0
for i,t in enumerate(d.tables):
    out.write(f"=== T{i} rows={len(t.rows)} cols={len(t.columns)} style={t.style.name if t.style else None}\n")
    for r in t.rows[:40]:
        cells=[]
        prev=None
        for c in r.cells:
            if c._tc is prev: continue
            prev=c._tc
            cells.append(c.text.strip().replace('\n',' / ')[:90])
        out.write(' | '.join(cells)+'\n')
