# The zero tables the synth ships with: the zeros of zeta and of the L-function mod 4 below a height, from the two
# lists zeta_zeros.py and l4_zeros.py make.
#
#   python3 zeta_zeros.py 12000 zeta_zeros.npy
#   python3 l4_zeros.py 12000            (writes l4_zeros.npy)
#   python3 make_table.py zeta_zeros.npy l4_zeros.npy 6100 ..
#
# Writes zeros.f32 (two little-endian 32-bit counts, then zeta's zeros, then the L-function's, as 32-bit floats:
# what zeta/partials.h reads) and zeros.json (the same two lists as base64, for the web version; copy it to web/).
# At height 6,100 a 32-bit float is exact to 0.0005: a 2,000th of the gap between two zeros.
import sys, json, base64, struct, os, numpy as np
gz, gl, T, out = np.load(sys.argv[1]), np.load(sys.argv[2]), float(sys.argv[3]), sys.argv[4]
gz, gl = gz[gz < T], gl[gl < T]
assert np.diff(gz).min() > 0.01 and np.diff(gl).min() > 0.01
z, l = gz.astype('<f4').tobytes(), gl.astype('<f4').tobytes()
open(os.path.join(out, 'zeros.f32'), 'wb').write(struct.pack('<II', len(gz), len(gl)) + z + l)
b64 = lambda b: base64.b64encode(b).decode()
json.dump({'height': T, 'zeta': int(len(gz)), 'l4': int(len(gl)), 'first': [round(float(g), 6) for g in gz[:3]], 'zetaZeros': b64(z), 'l4Zeros': b64(l)},
          open(os.path.join(out, 'zeros.json'), 'w'), separators=(',', ':'))
print(len(gz), 'zeta zeros,', len(gl), 'of the L-function, below', T)
