import docx
d=docx.Document('BaoCao_DATN_112.docx')
P=d.paragraphs
for i in (483,484,486,487,488,497,498):
    x=P[i]._p.xml
    import re
    x=re.sub(r' xmlns:\w+="[^"]+"','',x)
    print('-----',i,len(x)); print(x[:2500])
