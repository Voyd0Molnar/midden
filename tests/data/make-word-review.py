# Makes word-review.docx (python3 make-word-review.py word-review.docx); the file is kept in git.
# A DOCX shaped the way Word writes a reviewed document: runs split mid-word, formatting
# inside a commented range, a two-paragraph comment, a reply, an insertion inside a comment,
# a deletion across formatting, and a comment on a single point.
import sys, zipfile
W = 'xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main"'
A = 'w:author="Recenzentka" w:date="2026-12-12T08:30:00Z"'
def r(t, b=False, i=False):
    pr = ('<w:rPr>' + ('<w:b/>' if b else '') + ('<w:i/>' if i else '') + '</w:rPr>') if (b or i) else ''
    return f'<w:r>{pr}<w:t xml:space="preserve">{t}</w:t></w:r>'
def d(t, i=False):
    pr = '<w:rPr><w:i/></w:rPr>' if i else ''
    return f'<w:r>{pr}<w:delText xml:space="preserve">{t}</w:delText></w:r>'
body = ''.join([
  '<w:p><w:pPr><w:pStyle w:val="Heading1"/></w:pPr>', r('Teren i tekst'), '</w:p>',
  '<w:p>', r('Antropolog wraca z '), '<w:commentRangeStart w:id="0"/>', r('ter'), r('enu', i=True), r(' z notatkami'),
  '<w:commentRangeEnd w:id="0"/>', '<w:r><w:commentReference w:id="0"/></w:r>', r(' i nagraniami (Geertz 1973, s. 9).'), '</w:p>',
  '<w:p>', r('Opis gęsty '), f'<w:del w:id="10" {A}>', d('nie '), d('zawsze', i=True), d(' '), '</w:del>',
  r('oddziela fakty od interpretacji.'), '</w:p>',
  '<w:p>', '<w:commentRangeStart w:id="1"/>', r('Dziennikarz pisze szybciej'), f'<w:ins w:id="11" {A}>', r(', ale płycej'), '</w:ins>',
  '<w:commentRangeEnd w:id="1"/>', '<w:r><w:commentReference w:id="1"/></w:r>', r('.'), '</w:p>',
  '<w:p>', r('Filozof pyta, co to znaczy.'), '<w:commentRangeStart w:id="2"/><w:commentRangeEnd w:id="2"/>',
  '<w:r><w:commentReference w:id="2"/></w:r>', r(' Potem pyta jeszcze raz.'), '</w:p>',
])
doc = f'<?xml version="1.0" encoding="UTF-8" standalone="yes"?><w:document {W}><w:body>{body}</w:body></w:document>'
def c(i, paras, extra=''):
    ps = ''.join(f'<w:p><w:r><w:t xml:space="preserve">{p}</w:t></w:r></w:p>' for p in paras)
    return f'<w:comment w:id="{i}" {A}{extra}>{ps}</w:comment>'
com = (f'<?xml version="1.0" encoding="UTF-8" standalone="yes"?><w:comments {W}>'
       + c(0, ['Jakiego terenu?', 'Proszę nazwać miejsce badań.'])
       + c(1, ['Czy to uczciwe wobec reporterów?'])
       + c(2, ['Tu brakuje przykładu.']) + '</w:comments>')
ct = ('<?xml version="1.0" encoding="UTF-8" standalone="yes"?><Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">'
      '<Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Default Extension="xml" ContentType="application/xml"/>'
      '<Override PartName="/word/document.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml"/>'
      '<Override PartName="/word/comments.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.comments+xml"/></Types>')
rels = ('<?xml version="1.0" encoding="UTF-8" standalone="yes"?><Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">'
        '<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="word/document.xml"/></Relationships>')
drels = ('<?xml version="1.0" encoding="UTF-8" standalone="yes"?><Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">'
         '<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/comments" Target="comments.xml"/></Relationships>')
with zipfile.ZipFile(sys.argv[1], 'w', zipfile.ZIP_DEFLATED) as z:
    for n, t in [('[Content_Types].xml', ct), ('_rels/.rels', rels), ('word/document.xml', doc),
                 ('word/comments.xml', com), ('word/_rels/document.xml.rels', drels)]:
        z.writestr(n, t)
