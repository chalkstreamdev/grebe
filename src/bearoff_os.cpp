/*
 * bearoff_os.cpp - The one-sided bearoff leaf (see bearoff_os.h).
 */

#include "bearoff_os.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <numeric>
#include <vector>

static uint32_t pack (const int c[BEAROFF_OS_POINTS]) {
  uint32_t k = 0;
  for (int i = BEAROFF_OS_POINTS - 1; i >= 0; i--) k = (k << 4) | (uint32_t)c[i];
  return k;
}

static int32_t read_i32 (const uint8_t* p) {
  int32_t v;
  memcpy(&v, p, 4);
  return v;
}

int bearoff_os_load (BearoffTable* t, const uint8_t* buf, size_t len) {
  memset(t, 0, sizeof(*t));
  if (len < 20 || memcmp(buf, "BGBO", 4) != 0 || read_i32(buf + 4) != 1) return -1;
  int count = read_i32(buf + 8);
  int r = read_i32(buf + 12);
  int encoding = read_i32(buf + 16);
  size_t width = encoding == 0 ? 4 : encoding == 1 ? 2 : 0;
  if (count <= 0 || r <= 0 || width == 0) return -1;
  const uint8_t* counts = buf + 20;
  const uint8_t* body = counts + (size_t)count * BEAROFF_OS_POINTS;
  if (len != 20 + (size_t)count * BEAROFF_OS_POINTS + (size_t)count * 2 * r * width) return -1;

  t->count = count;
  t->r_max = r;
  t->keys = (uint32_t*)malloc(sizeof(uint32_t) * count);
  t->entry_of = (int32_t*)malloc(sizeof(int32_t) * count);
  t->dist = (double*)malloc(sizeof(double) * count * 2 * r);
  if (!t->keys || !t->entry_of || !t->dist) { bearoff_os_free(t); return -1; }

  std::vector<uint32_t> packed(count);
  for (int i = 0; i < count; i++) {
    int c[BEAROFF_OS_POINTS];
    for (int j = 0; j < BEAROFF_OS_POINTS; j++) c[j] = counts[i * BEAROFF_OS_POINTS + j];
    packed[i] = pack(c);
  }
  std::vector<int32_t> order(count);
  std::iota(order.begin(), order.end(), 0);
  std::sort(order.begin(), order.end(), [&](int32_t a, int32_t b) { return packed[a] < packed[b]; });
  for (int i = 0; i < count; i++) {
    t->keys[i] = packed[order[i]];
    t->entry_of[i] = order[i];
  }

  size_t n = (size_t)count * 2 * r;
  for (size_t i = 0; i < n; i++) {
    if (encoding == 0) {
      float v;
      memcpy(&v, body + i * 4, 4);
      t->dist[i] = (double)v;
    } else {
      uint16_t v;
      memcpy(&v, body + i * 2, 2);
      t->dist[i] = (double)v / 65535.0;
    }
  }
  return 0;
}

void bearoff_os_free (BearoffTable* t) {
  free(t->keys);
  free(t->entry_of);
  free(t->dist);
  t->keys = nullptr;
  t->entry_of = nullptr;
  t->dist = nullptr;
}

bool bearoff_os_applies (BoardState state) {
  BoardDecode d;
  bg_decode(state, &d);
  if (d.pips[0] || d.pips[25]) return false;
  for (int pip = 1; pip <= 24; pip++) {
    if (d.pips[pip] == 0) continue;
    if (d.colors[pip] == BG_BLACK && pip > 6) return false;
    if (d.colors[pip] == BG_WHITE && pip < 19) return false;
  }
  return true;
}

// Counts by distance to off, 1..6, for `side` (bearoff class only).
static void home_counts (const BoardDecode& d, int side, int c[BEAROFF_OS_POINTS]) {
  for (int k = 1; k <= BEAROFF_OS_POINTS; k++) {
    int pip = side == BG_BLACK ? k : 25 - k;
    c[k - 1] = (d.pips[pip] && d.colors[pip] == side) ? d.pips[pip] : 0;
  }
}

static const double* entry (const BearoffTable* t, const int c[BEAROFF_OS_POINTS]) {
  uint32_t key = pack(c);
  const uint32_t* hit = std::lower_bound(t->keys, t->keys + t->count, key);
  if (hit == t->keys + t->count || *hit != key) return nullptr;
  return t->dist + (size_t)t->entry_of[hit - t->keys] * 2 * t->r_max;
}

EvalResult bearoff_os_eval (const BearoffTable* t, BoardState state, int color) {
  BoardDecode d;
  bg_decode(state, &d);
  int me = color, opp = 1 - color;
  int cm[BEAROFF_OS_POINTS], co[BEAROFF_OS_POINTS];
  home_counts(d, me, cm);
  home_counts(d, opp, co);
  const double* em = entry(t, cm);
  const double* eo = entry(t, co);
  int off_me = me == BG_BLACK ? d.black_off : d.white_off;
  int off_opp = opp == BG_BLACK ? d.black_off : d.white_off;

  const int R = t->r_max;
  const double* f_me = em;
  const double* g_me = em + R;
  const double* f_opp = eo;
  const double* g_opp = eo + R;

  // On roll, my r-th roll precedes the opponent's r-th. Index [r-1] is
  // "exactly r rolls"; the cumulative sums are the opponent's (or my) chance
  // to be done within r rolls.
  double p = 0.0, pwg = 0.0, plg = 0.0;
  double F_opp = 0.0, G_opp = 0.0, G_me = 0.0;
  for (int r = 0; r < R; r++) {
    double surv_opp = 1.0 - F_opp;     // opponent not cleared in r rolls
    double surv_g = 1.0 - G_opp;       // opponent nothing off in r rolls
    p += f_me[r] * surv_opp;
    pwg += f_me[r] * surv_g;
    F_opp += f_opp[r];
    G_opp += g_opp[r];
    G_me += g_me[r];
    plg += f_opp[r] * (1.0 - G_me);    // by the opponent's r-th I had r rolls
  }
  if (off_opp != 0) pwg = 0.0;
  if (off_me != 0) plg = 0.0;

  float out[5] = {(float)p, (float)pwg, 0.0f, (float)plg, 0.0f};
  return eval_result_from_output(out);
}
