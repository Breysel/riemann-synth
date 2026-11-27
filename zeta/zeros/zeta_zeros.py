# The zeros of Riemann's zeta function on the critical line below a height T, from Arb (python-flint), which isolates
# them rigorously:  python3 zeta-zeros.py 30000 zeta_zeros.npy   (pip install python-flint numpy; a few minutes)
import sys, numpy as np
from flint import acb, arb
T, out = float(sys.argv[1]), sys.argv[2]
n = int(round(float(arb(T).zeta_nzeros().mid())))
zeros = []
for start in range(1, n + 1, 2000):
    zeros += [float(z.imag.mid()) for z in acb.zeta_zeros(start, min(2000, n + 1 - start))]
np.save(out, np.array(zeros))
print(len(zeros), 'zeros below', T, 'first', zeros[0], 'last', zeros[-1])
