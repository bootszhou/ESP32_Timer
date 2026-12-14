import io
from docx import Document
from docx.table import Table
from docx.text.paragraph import Paragraph
from docx.oxml.ns import qn

path = "硬件说明.docx"
doc = Document(path)

out = io.StringIO()
def p(s=""):
    out.write(s + "\n")

def iter_block_items(parent):
    body = parent.element.body
    for child in body.iterchildren():
        if child.tag == qn('w:p'):
            yield Paragraph(child, parent)
        elif child.tag == qn('w:tbl'):
            yield Table(child, parent)

n = 0
for block in iter_block_items(doc):
    if isinstance(block, Paragraph):
        t = block.text.strip()
        style = block.style.name if block.style is not None else ""
        if t:
            p(f"[P:{style}] {t}")
    else:
        n += 1
        p(f"=== TABLE {n} ===")
        for row in block.rows:
            cells = [c.text.strip().replace("\n", " / ") for c in row.cells]
            p(" | ".join(cells))
        p("=== END TABLE ===")

rels = doc.part.rels
imgs = [r for r in rels.values() if "image" in r.reltype]
p(f"\n[IMAGES] {len(imgs)}")
for r in imgs:
    p("   " + r.target_ref)

with open("hardware_dump.txt", "w", encoding="utf-8") as f:
    f.write(out.getvalue())
print("written", len(out.getvalue()))
