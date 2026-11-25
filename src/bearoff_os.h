/*
 * bearoff_os.h - The one-sided bearoff table as a leaf (spike Task 5).
 *
 * The table is PureTD's (bearoff.py build_table, MIT): for each of the
 * 54,264 ways to place up to 15 checkers on the six home points, the
 * distribution of rolls to bear all off (f, the play minimizing expected
 * rolls to clear) and to the first checker off (g, the play minimizing
 * expected rolls to the first checker off). A two-sided bearoff-class
 * position (both sides all home, nobody on the bar) gets its five
 * probabilities by cross-side convolution of the two sides' entries, which
 * is exact for that policy. Gammons count only while the loser has nothing
 * off, and the bearoff class has no backgammons. A port of exact_probs5.
 *
 * File (tools/export_bearoff.py writes it), little-endian:
 *   char[4]  magic "BGBO"
 *   int32    version (1)
 *   int32    position count (54,264)
 *   int32    distribution length R (24)
 *   int32    encoding: 0 = float32, 1 = uint16 fixed point at 1/65535
 *   uint8[count][6]      the checker counts on points 1..6 of each entry
 *   T[count][2][R]       f then g for each entry, T per the encoding
 * The counts are stored, not recomputed, so the C side never has to repeat
 * PureTD's index order (sorted by pip count, stable over the loop order).
 */

#ifndef BGDB_BEAROFF_OS_H
#define BGDB_BEAROFF_OS_H

#include <cstddef>
#include <cstdint>
#include "backgammon.hpp"
#include "eval/eval_types.h"

#define BEAROFF_OS_POINTS 6

struct BearoffTable {
  int count;
  int r_max;
  uint32_t* keys;      /* packed counts, sorted, for binary search */
  int32_t* entry_of;   /* entry index of keys[i] */
  double* dist;        /* [count][2][r_max]: f then g */
};

/* Parse a table buffer. Returns 0 on success; the table owns its memory. */
int bearoff_os_load (BearoffTable* t, const uint8_t* buf, size_t len);
void bearoff_os_free (BearoffTable* t);

/* Both sides all home and nobody on the bar (bearoff.py is_bearoff_class). */
bool bearoff_os_applies (BoardState state);

/* Five probabilities from `color`'s view, `color` on roll. */
EvalResult bearoff_os_eval (const BearoffTable* t, BoardState state, int color);

#endif
