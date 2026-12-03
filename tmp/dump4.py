import docx,re,os
d=docx.Document('BaoCao_DATN_112.docx')
P=d.paragraphs
os.makedirs('tmp/docimg',exist_ok=True)
for i,p in enumerate(P):
    m=re.findall(r'r:embed="(rId\d+)"',p._p.xml)
    if m:
        # caption next paragraphs
        cap=''
        for j in range(i+1,i+4):
            if P[j].text.strip().startswith(('Hình','Bảng')): cap=P[j].text.strip()[:60];break
        part=d.part.related_parts[m[0]]
        fn=f'tmp/docimg/p{i}_{m[0]}'+os.path.splitext(part.partname)[1]
        open(fn,'wb').write(part.blob)
        print(i,m,cap,len(part.blob),fn)
