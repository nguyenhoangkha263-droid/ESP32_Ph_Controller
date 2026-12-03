# -*- coding: utf-8 -*-
"""Helpers: tracked-style editing (red/strike = deleted, green = added) for python-docx."""
import copy
import re
from docx.oxml import parse_xml
from docx.oxml.ns import qn, nsdecls
from docx.shared import Cm
from docx.text.paragraph import Paragraph

GREEN = '00B050'
RED = 'FF0000'
W = 'http://schemas.openxmlformats.org/wordprocessingml/2006/main'
XML_SPACE = '{http://www.w3.org/XML/1998/namespace}space'

RPR_ORDER = ['rStyle', 'rFonts', 'b', 'bCs', 'i', 'iCs', 'caps', 'smallCaps', 'strike', 'dstrike',
             'outline', 'shadow', 'emboss', 'imprint', 'noProof', 'snapToGrid', 'vanish', 'webHidden',
             'color', 'spacing', 'w', 'kern', 'position', 'sz', 'szCs', 'highlight', 'u', 'effect',
             'bdr', 'shd', 'fitText', 'vertAlign', 'rtl', 'cs', 'em', 'lang', 'eastAsianLayout', 'specVanish']


def _el(tag, **attrs):
    e = parse_xml('<%s %s/>' % (tag, nsdecls('w')))
    for k, v in attrs.items():
        e.set(qn('w:' + k), v)
    return e


def rpr_set(rPr, name, **attrs):
    """Insert/replace child `w:name` of rPr respecting schema order."""
    for old in rPr.findall(qn('w:' + name)):
        rPr.remove(old)
    new = _el('w:' + name, **attrs)
    idx = RPR_ORDER.index(name)
    for ch in list(rPr):
        local = ch.tag.split('}')[1]
        if local in RPR_ORDER and RPR_ORDER.index(local) > idx:
            ch.addprevious(new)
            return new
    rPr.append(new)
    return new


def rpr_remove(rPr, name):
    for old in rPr.findall(qn('w:' + name)):
        rPr.remove(old)


def get_rpr(r):
    """get/create w:rPr of a w:r or m:r"""
    rPr = r.find(qn('w:rPr'))
    if rPr is None:
        rPr = _el('w:rPr')
        if r.tag == qn('m:r'):
            mrpr = r.find(qn('m:rPr'))
            if mrpr is not None:
                mrpr.addnext(rPr)
            else:
                r.insert(0, rPr)
        else:
            r.insert(0, rPr)
    return rPr


def mark_run_del(r):
    rPr = get_rpr(r)
    rpr_set(rPr, 'color', val=RED)
    rpr_set(rPr, 'strike')


def mark_run_add(r):
    rPr = get_rpr(r)
    rpr_remove(rPr, 'highlight')
    rpr_set(rPr, 'color', val=GREEN)


def red_outline_pics(el):
    for sp in el.iter('{http://schemas.openxmlformats.org/drawingml/2006/picture}spPr'):
        if sp.find('{http://schemas.openxmlformats.org/drawingml/2006/main}ln') is None:
            ln = parse_xml('<a:ln xmlns:a="http://schemas.openxmlformats.org/drawingml/2006/main" w="38100">'
                           '<a:solidFill><a:srgbClr val="FF0000"/></a:solidFill></a:ln>')
            sp.append(ln)


def mark_del_el(el):
    """Mark everything under a w:p / w:tc / w:tbl element as deleted (red + strike)."""
    for r in el.iter(qn('w:r')):
        if r.find(qn('w:t')) is not None or r.find(qn('w:drawing')) is None:
            if r.find(qn('w:t')) is not None:
                mark_run_del(r)
    for r in el.iter(qn('m:r')):
        mark_run_del(r)
    red_outline_pics(el)


# ---------- run building ----------
def make_run(text, color=GREEN, bold=False, italic=False, sub=False, sup=False, font=None, size=None):
    r = _el('w:r')
    rPr = _el('w:rPr')
    r.append(rPr)
    if font:
        rf = _el('w:rFonts')
        for a in ('ascii', 'eastAsia', 'hAnsi', 'cs'):
            rf.set(qn('w:' + a), font)
        rPr.append(rf)
    if bold:
        rPr.append(_el('w:b'))
        rPr.append(_el('w:bCs'))
    if italic:
        rPr.append(_el('w:i'))
        rPr.append(_el('w:iCs'))
    if color:
        rpr_set(rPr, 'color', val=color)
    if size:
        rpr_set(rPr, 'sz', val=str(size))
        rpr_set(rPr, 'szCs', val=str(size))
    if sub:
        rpr_set(rPr, 'vertAlign', val='subscript')
    if sup:
        rpr_set(rPr, 'vertAlign', val='superscript')
    t = _el('w:t')
    t.text = text
    t.set(XML_SPACE, 'preserve')
    r.append(t)
    return r


MARK = re.compile(r'(\*\*.+?\*\*|_\{.+?\}|\^\{.+?\}|`.+?`)')


def runs_from_markup(text, color=GREEN, bold=False, italic=False, font=None, size=None):
    out = []
    for part in MARK.split(text):
        if not part:
            continue
        if part.startswith('**') and part.endswith('**') and len(part) > 4:
            out.append(make_run(part[2:-2], color, True, italic, font=font, size=size))
        elif part.startswith('_{'):
            out.append(make_run(part[2:-1], color, bold, italic, sub=True, font=font, size=size))
        elif part.startswith('^{'):
            out.append(make_run(part[2:-1], color, bold, italic, sup=True, font=font, size=size))
        elif part.startswith('`') and part.endswith('`') and len(part) > 2:
            out.append(make_run(part[1:-1], color, bold, italic, font='Courier New', size=size))
        else:
            out.append(make_run(part, color, bold, italic, font=font, size=size))
    return out


# ---------- inline replacement ----------
def _text_runs(p):
    return [r for r in p.findall(qn('w:r')) if r.find(qn('w:t')) is not None]


def _rtext(r):
    return ''.join(t.text or '' for t in r.findall(qn('w:t')))


def _set_rtext(r, s):
    ts = r.findall(qn('w:t'))
    for t in ts[1:]:
        r.remove(t)
    ts[0].text = s
    ts[0].set(XML_SPACE, 'preserve')


def _split(r, k):
    """split run r at char offset k -> (left, right)"""
    s = _rtext(r)
    right = copy.deepcopy(r)
    _set_rtext(r, s[:k])
    _set_rtext(right, s[k:])
    r.addnext(right)
    return r, right


def find_span(p, old):
    """return the list of runs exactly covering `old` (splitting as needed)"""
    runs = _text_runs(p)
    full = ''.join(_rtext(r) for r in runs)
    pos = full.find(old)
    if pos < 0:
        raise ValueError('substring not found: %r in %r' % (old, full[:120]))
    end = pos + len(old)
    # split at end first then start
    off = 0
    for r in runs:
        s = _rtext(r)
        a, b = off, off + len(s)
        if a < end < b:
            _split(r, end - a)
            break
        off = b
    runs = _text_runs(p)
    off = 0
    for r in runs:
        s = _rtext(r)
        a, b = off, off + len(s)
        if a < pos < b:
            _split(r, pos - a)
            break
        off = b
    runs = _text_runs(p)
    off = 0
    sel = []
    for r in runs:
        s = _rtext(r)
        a, b = off, off + len(s)
        if a >= pos and b <= end and len(s) > 0:
            sel.append(r)
        off = b
    return sel


def _new_like(r, text):
    nr = copy.deepcopy(r)
    for ch in list(nr):
        if ch.tag != qn('w:rPr'):
            nr.remove(ch)
    rPr = get_rpr(nr)
    rpr_remove(rPr, 'strike')
    rpr_remove(rPr, 'highlight')
    rpr_set(rPr, 'color', val=GREEN)
    t = _el('w:t')
    t.text = text
    t.set(XML_SPACE, 'preserve')
    nr.append(t)
    return nr


def repl(p, old, new):
    """Replace substring `old` by `new` inside paragraph element p: old -> red strike, new -> green."""
    p = getattr(p, '_p', p)
    sel = find_span(p, old)
    for r in sel:
        mark_run_del(r)
    if new:
        nr_list = runs_from_markup(new)
        brPr = sel[0].find(qn('w:rPr'))
        last = sel[-1]
        for nr in nr_list:
            nrPr = get_rpr(nr)
            if brPr is not None:
                for ch in brPr:
                    local = ch.tag.split('}')[1]
                    if local in ('color', 'strike', 'highlight', 'vertAlign'):
                        continue
                    if nrPr.find(ch.tag) is None:
                        rpr_set_copy(nrPr, ch)
            last.addnext(nr)
            last = nr
    return sel


def rpr_set_copy(rPr, ch):
    local = ch.tag.split('}')[1]
    if local not in RPR_ORDER:
        rPr.append(copy.deepcopy(ch))
        return
    for old in rPr.findall(ch.tag):
        rPr.remove(old)
    new = copy.deepcopy(ch)
    idx = RPR_ORDER.index(local)
    for c in list(rPr):
        l2 = c.tag.split('}')[1]
        if l2 in RPR_ORDER and RPR_ORDER.index(l2) > idx:
            c.addprevious(new)
            return
    rPr.append(new)


def ins_after(p, anchor, new):
    """Insert green text right after substring `anchor` (anchor untouched)."""
    p = getattr(p, '_p', p)
    sel = find_span(p, anchor)
    last = sel[-1]
    for nr in runs_from_markup(new):
        last.addnext(nr)
        last = nr


def append_text(p, new):
    p = getattr(p, '_p', p)
    last = None
    for ch in p:
        if ch.tag in (qn('w:r'), qn('m:oMath'), qn('w:bookmarkEnd')):
            last = ch
    for nr in runs_from_markup(new):
        if last is not None:
            last.addnext(nr)
            last = nr
        else:
            p.append(nr)
            last = nr


# ---------- paragraph builders ----------
def new_p(template_p, text='', kind='body', runs=None, strip_keep=False):
    """create a green paragraph whose pPr is cloned from template_p (element or Paragraph)."""
    template_p = getattr(template_p, '_p', template_p)
    p = _el('w:p')
    ppr = template_p.find(qn('w:pPr'))
    if ppr is not None:
        np_ = copy.deepcopy(ppr)
        # remove paragraph mark run props & section stuff
        for tag in ('w:sectPr', 'w:rPr', 'w:numPr'):
            for x in np_.findall(qn(tag)):
                np_.remove(x)
        p.append(np_)
    if runs is None:
        if kind == 'code':
            runs = [make_run(text, GREEN, font='Courier New', size=19)]
        elif kind == 'src':
            runs = [make_run(text, GREEN, italic=True, size=22)]
        else:
            runs = runs_from_markup(text)
    for r in runs:
        p.append(r)
    return p


def add_after(ref, new_el):
    ref = getattr(ref, '_p', ref)
    ref = getattr(ref, '_tbl', ref)
    ref.addnext(new_el)
    return new_el


def del_par(p):
    p = getattr(p, '_p', p)
    mark_del_el(p)
    return p


def picture_par(doc, template_p, path, width_cm, height_cm_max=19.5):
    from PIL import Image
    w, h = Image.open(path).size
    wcm = width_cm
    hcm = wcm * h / w
    if hcm > height_cm_max:
        hcm = height_cm_max
        wcm = hcm * w / h
    p = new_p(template_p, '', runs=[])
    para = Paragraph(p, doc._body)
    para.add_run().add_picture(path, width=Cm(wcm), height=Cm(hcm))
    return p


# ---------- table helpers ----------
def cell_paras(tc):
    return tc.findall(qn('w:p'))


def cell_set(tc, text, code=False):
    """tc: w:tc element (or docx _Cell). old paragraphs red/strike, new green paragraph(s) appended."""
    tc = getattr(tc, '_tc', tc)
    paras = cell_paras(tc)
    old_text = ''.join(''.join(t.text or '' for t in p.iter(qn('w:t'))) for p in paras)
    first = paras[0]
    base_r = None
    for r in first.iter(qn('w:r')):
        if r.find(qn('w:t')) is not None:
            base_r = r
            break
    for p in paras:
        mark_del_el(p)
    lines = text if isinstance(text, list) else [text]
    last = paras[-1]
    for ln in lines:
        p = _el('w:p')
        ppr = first.find(qn('w:pPr'))
        if ppr is not None:
            p.append(copy.deepcopy(ppr))
        if code:
            for r in runs_from_markup(ln, font='Courier New', size=19):
                p.append(r)
        else:
            for r in runs_from_markup(ln):
                if base_r is not None:
                    brPr = base_r.find(qn('w:rPr'))
                    nrPr = get_rpr(r)
                    if brPr is not None:
                        for ch in brPr:
                            local = ch.tag.split('}')[1]
                            if local in ('color', 'strike', 'highlight', 'vertAlign'):
                                continue
                            if nrPr.find(ch.tag) is None:
                                rpr_set_copy(nrPr, ch)
                p.append(r)
        last.addnext(p)
        last = p
    return old_text


def cell_text(tc):
    tc = getattr(tc, '_tc', tc)
    return ''.join(t.text or '' for t in tc.iter(qn('w:t')))


def tr_new(tpl_tr, texts):
    """clone a row, replace its texts with green text."""
    tr = copy.deepcopy(tpl_tr)
    tcs = tr.findall(qn('w:tc'))
    for tc, text in zip(tcs, texts):
        paras = cell_paras(tc)
        first = paras[0]
        base_rpr = None
        for r in first.iter(qn('w:r')):
            if r.find(qn('w:rPr')) is not None:
                base_rpr = copy.deepcopy(r.find(qn('w:rPr')))
                break
        for p in paras[1:]:
            tc.remove(p)
        for ch in list(first):
            if ch.tag != qn('w:pPr'):
                first.remove(ch)
        for r in runs_from_markup(text):
            if base_rpr is not None:
                nrPr = get_rpr(r)
                for ch in base_rpr:
                    local = ch.tag.split('}')[1]
                    if local in ('color', 'strike', 'highlight', 'vertAlign'):
                        continue
                    if nrPr.find(ch.tag) is None:
                        rpr_set_copy(nrPr, ch)
            first.append(r)
    # body rows shouldn't be header rows
    trPr = tr.find(qn('w:trPr'))
    if trPr is not None:
        for h in trPr.findall(qn('w:tblHeader')):
            trPr.remove(h)
    return tr


def edit_table(tbl, spec, extra=None, tpl_row=None):
    """tbl: python-docx Table. spec: dict {row_index: 'del' | [text|None,...]}.
       extra: list of row-text lists appended at the end (green rows)."""
    trs = tbl._tbl.findall(qn('w:tr'))
    for ri, sp in spec.items():
        tr = trs[ri]
        tcs = tr.findall(qn('w:tc'))
        if sp == 'del':
            mark_del_el(tr)
        else:
            for tc, t in zip(tcs, sp):
                if t is not None:
                    cell_set(tc, t)
    last = trs[-1]
    tpl = tpl_row if tpl_row is not None else trs[1]
    for texts in (extra or []):
        nr = tr_new(tpl, texts)
        last.addnext(nr)
        last = nr


def new_table_after(ref, tpl_tbl, header, rows, widths=None):
    """clone a table template (python-docx Table or element) with new green content; returns element."""
    tpl = getattr(tpl_tbl, '_tbl', tpl_tbl)
    tbl = copy.deepcopy(tpl)
    trs = tbl.findall(qn('w:tr'))
    head_tpl, body_tpl = trs[0], trs[1]
    for tr in trs:
        tbl.remove(tr)
    ncol = len(head_tpl.findall(qn('w:tc')))
    assert ncol == len(header), (ncol, len(header))
    if widths:
        grid = tbl.find(qn('w:tblGrid'))
        for gc, wv in zip(grid.findall(qn('w:gridCol')), widths):
            gc.set(qn('w:w'), str(wv))

    def fix_w(tr):
        if widths:
            for tc, wv in zip(tr.findall(qn('w:tc')), widths):
                tcw = tc.find(qn('w:tcPr')).find(qn('w:tcW'))
                tcw.set(qn('w:w'), str(wv))
        return tr
    # header: keep bold sz etc.
    h = tr_new(head_tpl, header)
    trPr = h.find(qn('w:trPr'))
    if trPr is not None and trPr.find(qn('w:tblHeader')) is None:
        trPr.append(_el('w:tblHeader'))
    tbl.append(fix_w(h))
    for row in rows:
        tbl.append(fix_w(tr_new(body_tpl, row)))
    ref = getattr(ref, '_p', ref)
    ref = getattr(ref, '_tbl', ref)
    ref.addnext(tbl)
    return tbl


# ---------- equations ----------
M_NS = nsdecls('w', 'm')


def mr(text, color=GREEN):
    return ('<m:r><w:rPr><w:rFonts w:ascii="Cambria Math" w:hAnsi="Cambria Math"/>'
            '<w:color w:val="%s"/></w:rPr><m:t xml:space="preserve">%s</m:t></m:r>' % (color, text))


def mfrac(n, d):
    return '<m:f><m:num>%s</m:num><m:den>%s</m:den></m:f>' % (n, d)


def msub(e, s):
    return '<m:sSub><m:e>%s</m:e><m:sub>%s</m:sub></m:sSub>' % (e, s)


def mnary(chr_, sub, sup, e):
    return ('<m:nary><m:naryPr><m:chr m:val="%s"/><m:limLoc m:val="undOvr"/></m:naryPr>'
            '<m:sub>%s</m:sub><m:sup>%s</m:sup><m:e>%s</m:e></m:nary>' % (chr_, sub, sup, e))


def eq_par(template_p, omml_inner, number):
    template_p = getattr(template_p, '_p', template_p)
    ppr = copy.deepcopy(template_p.find(qn('w:pPr')))
    xml = ('<w:p %s><w:r><w:tab/></w:r><m:oMath>%s</m:oMath>'
           '<w:r><w:rPr><w:color w:val="%s"/></w:rPr><w:tab/><w:t>(%s)</w:t></w:r></w:p>'
           % (M_NS, omml_inner, GREEN, number))
    p = parse_xml(xml)
    if ppr is not None:
        p.insert(0, ppr)
    return p
