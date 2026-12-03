import docx,re
from lxml import etree
d=docx.Document('BaoCao_DATN_112.docx')
P=d.paragraphs\nOUT=open('tmp/chk1.txt','w',encoding='utf-8')
def show(el,n=1800):
    s=etree.tostring(el,pretty_print=True).decode()
    s=re.sub(r' xmlns:\w+="[^"]+"','',s)
    OUT.write(s[:n]+'\n-----\n')
for i in (481,482,487,498,508,510,525):
    OUT.write(str(i)+'\n'); show(P[i]._p)

