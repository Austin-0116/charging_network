import os
for root, dirs, files in os.walk('.'):
    for f in files:
        if '日报' in f: print(os.path.join(root,f))