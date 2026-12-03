import docx,sys
d=docx.Document('BaoCao_DATN_112.docx')
out=open('tmp/paras_full.txt','w',encoding='utf-8')
for i,p in enumerate(d.paragraphs):
    out.write('%d [%s r=%d] %s\n'%(i,p.style.name,len(p.runs),p.text))
