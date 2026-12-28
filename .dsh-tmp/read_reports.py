import os
from docx import Document
for root, dirs, files in os.walk('.'):
    for name in files:
        if '日报' in name and name.endswith('.docx'):
            f=os.path.join(root,name)
            print('====', f)
            d=Document(f)
            for p in d.paragraphs:
                if p.text.strip(): print(p.text.strip())
            for t in d.tables:
                for row in t.rows: print(' | '.join(c.text.strip().replace('\n',' ') for c in row.cells))