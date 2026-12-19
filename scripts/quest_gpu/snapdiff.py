import sys
from PIL import Image
import numpy as np

a = np.asarray(Image.open(sys.argv[1]).convert("RGB"), dtype=np.int16)
b = np.asarray(Image.open(sys.argv[2]).convert("RGB"), dtype=np.int16)
d = b - a
ad = np.abs(d)
print("meanabs %.3f  >4: %d  >8: %d  >15: %d  max %d  (darker>15 %d, brighter>15 %d)" % (ad.mean(), (ad > 4).sum(), (ad > 8).sum(), (ad > 15).sum(), ad.max(), (d < -15).sum(), (d > 15).sum()))
la = a.max(axis=2)
lb = b.max(axis=2)
print("blackspot (base>8 cand<3): %d" % ((la > 8) & (lb < 3)).sum())
ys, xs = np.where((la > 8) & (lb < 3))
if len(ys):
    print("  bbox x %d-%d y %d-%d" % (xs.min(), xs.max(), ys.min(), ys.max()))
