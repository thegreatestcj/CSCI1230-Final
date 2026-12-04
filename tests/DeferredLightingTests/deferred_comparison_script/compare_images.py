import csv
import sys
from pathlib import Path
import numpy as np
from PIL import Image

source = Path(sys.argv[1]) if len(sys.argv)>1 else Path(__file__).parent
out = Path(sys.argv[2]) if len(sys.argv)>2 else source / 'comparison'
out.mkdir(parents=True, exist_ok=True)
rows = []
for p in sorted(source.glob('*_1.png')):
    name = p.name[:-6]
    q = source / (name + '_8.png')
    if not q.exists():
        print('Missing pair:', p.name); continue
    a = np.asarray(Image.open(p).convert('RGB'), dtype=np.float64)
    b = np.asarray(Image.open(q).convert('RGB'), dtype=np.float64)
    if a.shape != b.shape:
        print('Size mismatch:', name); continue
    d = np.abs(a-b)
    fg = np.any((a != 0) | (b != 0), axis=2)
    row = dict(scene=name,width=a.shape[1],height=a.shape[0],mae=d.mean(),rmse=np.sqrt(np.mean(d*d)),max_error=int(d.max()),identical_pixels_pct=100*np.mean(np.all(d==0,axis=2)),within_one_pct=100*np.mean(np.all(d<=1,axis=2)),nonblack_union_mae=d[fg].mean() if fg.any() else 0)
    rows.append(row)
    Image.fromarray(np.clip(d*10,0,255).astype(np.uint8)).save(out/(name+'_difference_x10.png'))
    print(row)
if rows:
    with (out/'results.csv').open('w',newline='') as f:
        writer=csv.DictWriter(f,fieldnames=rows[0].keys());writer.writeheader();writer.writerows(rows)
