import docx,re
d=docx.Document('BaoCao_DATN_112.docx')
P=d.paragraphs
for i in (510,514):
    x=re.sub(r' xmlns:\w+="[^"]+"','',P[i]._p.xml)
    print('-----',i,len(x)); print(x[:3500])
t=d.tables[37]
x=re.sub(r' xmlns:\w+="[^"]+"','',t._tbl.xml)
print(x[:4500])
