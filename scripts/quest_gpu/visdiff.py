import sys
from PIL import Image
import numpy as np

a_p, b_p, out = sys.argv[1], sys.argv[2], sys.argv[3]
A = Image.open(a_p).convert("RGB")
B = Image.open(b_p).convert("RGB")
a = np.asarray(A, dtype=np.int16)
b = np.asarray(B, dtype=np.int16)
d = np.abs(b - a).max(axis=2)
print("diff: mean %.3f  px>8 %d  px>15 %d  px>30 %d  max %d" % (d.mean(), (d > 8).sum(), (d > 15).sum(), (d > 30).sum(), d.max()))
H, W = d.shape
Image.fromarray(np.clip(d * 8, 0, 255).astype(np.uint8)).save(out + "_x8.png")
# worst tile 160x160 on a 40px grid
T = 160
best = (0, 0, 0)
for y in range(0, H - T, 40):
    for x in range(0, W - T, 40):
        s = int(d[y:y + T, x:x + T].sum())
        if s > best[0]:
            best = (s, x, y)
s, x, y = best
print("worst tile at", x, y, "sum", s, "px>15", int((d[y:y + T, x:x + T] > 15).sum()))
ca = A.crop((x, y, x + T, y + T)); cb = B.crop((x, y, x + T, y + T))
cd = Image.fromarray(np.clip(d[y:y + T, x:x + T] * 8, 0, 255).astype(np.uint8)).convert("RGB")
Z = 3
sheet = Image.new("RGB", (T * Z * 3 + 16, T * Z), (0, 0, 0))
for i, im in enumerate([ca, cb, cd]):
    sheet.paste(im.resize((T * Z, T * Z), Image.NEAREST), (i * (T * Z + 8), 0))
sheet.save(out + "_worstcrop.png")
# distribution of diff by row bands
for band in range(0, H, H // 4):
    print("  rows %4d-%4d: mean %.3f px>15 %d" % (band, band + H // 4, d[band:band + H // 4].mean(), (d[band:band + H // 4] > 15).sum()))
