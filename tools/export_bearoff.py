"""Build PureTD's one-sided bearoff table and export it for the engine (spike Task 5).

1. Runs the vendored bearoff.build_table() with its cache path in build/
   (skipped when build/bearoff-os6g.npz already exists).
2. Writes two flat files in the format src/bearoff_os.h documents:
     build/bearoff-os6.bin      float32 distributions
     build/bearoff-os6-u16.bin  uint16 fixed point at 1/65535
3. Writes build/bearoff-parity.jsonl: a header row with the measured bounds,
   then 2,000 random bearoff-class positions with PureTD's exact_probs5 from
   the float32 table (the native test's reference). The uint16 bound is the
   largest exact_probs5 difference that quantization causes on those
   positions, plus 1e-6 for float32 output rounding.

Run from local-engine/tools/:
    UV_PROJECT_ENVIRONMENT=.venv-wsl uv run python export_bearoff.py
"""

import json
import random
import struct
import sys
import time
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parent.parent
PURETD = ROOT / 'vendor' / 'puretd'
BUILD = ROOT / 'build'
NPZ = BUILD / 'bearoff-os6g.npz'
OUT_F32 = BUILD / 'bearoff-os6.bin'
OUT_U16 = BUILD / 'bearoff-os6-u16.bin'
PARITY = BUILD / 'bearoff-parity.jsonl'
SEED = 20261024
PARITY_COUNT = 2000

sys.path.insert(0, str(PURETD))
import bearoff  # noqa: E402
from backgammon_engine import BLACK, WHITE, BoardState  # noqa: E402


def write_table(path, counts, f, g, encoding):
    n, r = f.shape
    with path.open('wb') as out:
        out.write(b'BGBO')
        out.write(struct.pack('<iiii', 1, n, r, encoding))
        out.write(counts.astype(np.uint8).tobytes())
        body = np.stack([f, g], axis=1)  # [n][2][r]
        if encoding == 0:
            out.write(body.astype('<f4').tobytes())
        else:
            out.write(np.round(np.clip(body, 0.0, 1.0) * 65535.0).astype('<u2').tobytes())


def random_state(rng):
    me = [0] * 6
    opp = [0] * 6
    for side in (me, opp):
        for _ in range(rng.randint(1, 15)):
            side[rng.randrange(6)] += 1
    points = [0] * 24
    for i in range(6):
        points[i] = me[i]  # WHITE home: indices 0..5
        points[23 - i] = -opp[i]  # BLACK home: indices 23..18
    off = [15 - sum(me), 15 - sum(opp)]
    return BoardState(points, [0, 0], off, rng.choice([WHITE, BLACK]))


def exact_with(state, f, g, index):
    """exact_probs5 against an alternative (f, g) pair, for the quantization bound."""
    saved = bearoff._TABLE
    bearoff._TABLE = {'index': index, 'f': f, 'g': g, 'mu': saved['mu']}
    try:
        return bearoff.exact_probs5(state)
    finally:
        bearoff._TABLE = saved


def main():
    BUILD.mkdir(parents=True, exist_ok=True)
    if not NPZ.exists():
        t0 = time.monotonic()
        bearoff.build_table(str(NPZ), progress=True)
        print(f'built {NPZ.name} in {time.monotonic() - t0:.0f} s')
    d = np.load(NPZ)
    counts, f, g = d['counts'], d['f'].astype(np.float64), d['g'].astype(np.float64)
    print(f'positions {len(counts)}, R {f.shape[1]}')

    write_table(OUT_F32, counts, f, g, 0)
    write_table(OUT_U16, counts, f, g, 1)
    fq = np.round(np.clip(f, 0, 1) * 65535.0) / 65535.0
    gq = np.round(np.clip(g, 0, 1) * 65535.0) / 65535.0
    dist_err = max(float(np.abs(fq - f).max()), float(np.abs(gq - g).max()))
    print(f'{OUT_F32.name}: {OUT_F32.stat().st_size:,} bytes')
    print(
        f'{OUT_U16.name}: {OUT_U16.stat().st_size:,} bytes, max distribution error {dist_err:.3g}'
    )

    bearoff.load_table(str(NPZ))
    index = bearoff._TABLE['index']
    rng = random.Random(SEED)
    rows, worst = [], 0.0
    for n in range(PARITY_COUNT):
        s = random_state(rng)
        p = bearoff.exact_probs5(s)
        q = exact_with(s, fq, gq, index)
        worst = max(worst, float(np.abs(p - q).max()))
        rows.append(
            {
                'id': n,
                'points': s.points,
                'bar': s.bar,
                'off': s.off,
                'turn': s.turn,
                'probs': [float(v) for v in p],
            }
        )
    bound = worst + 1e-6
    with PARITY.open('w') as out:
        out.write(json.dumps({'uint16Bound': bound, 'distributionError': dist_err}) + '\n')
        for r in rows:
            out.write(json.dumps(r) + '\n')
    print(
        f'{PARITY.name}: {len(rows)} positions; '
        f'uint16 exact_probs5 max error {worst:.3g}, bound {bound:.3g}'
    )


if __name__ == '__main__':
    main()
