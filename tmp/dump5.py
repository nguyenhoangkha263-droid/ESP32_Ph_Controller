import docx,collections
d=docx.Document('BaoCao_DATN_112.docx')
body=d.element.body
c=collections.Counter(ch.tag.split('}')[1] for ch in body)
print(c)
# find children index where "CHƯƠNG 1" text appears
for i,ch in enumerate(body):
    t=''.join(ch.itertext())
    if 'CHƯƠNG 1' in t or 'Bảng 1.2' in t[:20]:
        print(i,ch.tag.split('}')[1],t[:100])
# print sdt children
for i,ch in enumerate(body):
    if ch.tag.endswith('sdt'):
        print('sdt',i,''.join(ch.itertext())[:150])
print(d.settings.element.xml[:1500])
