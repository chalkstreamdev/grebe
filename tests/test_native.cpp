/*
 * test_native.cpp - Native tests for the local engine (spike Tasks 4 and 5).
 *
 * Run from local-engine/: make test. Needs build/puretd-prob5-512-512-256-256.bin
 * and build/parity-reference.jsonl (tools/export_net.py, tools/parity_reference.py),
 * and for the bearoff cases build/bearoff-os6.bin and build/bearoff-parity.jsonl
 * (tools/export_bearoff.py).
 *
 *   - 0-ply parity: every parity-reference position matches PureTD's Python
 *     model to 1e-4 per probability (the spike's first stop rule).
 *   - Seat symmetry: a position with the on-roll side as WHITE gives the same
 *     leaf as its mirror with the on-roll side as BLACK.
 *   - Move generation: the root generator yields as many distinct plays as
 *     HedgeHog's explore_delta for every parity position and roll.
 *   - The opening 3-1 at 0-ply ranks 8/5 6/5 first (a sanity check).
 *   - Reduced and full-width search agree exactly at ply 1.
 *   - DMP: the cube verdict is never a double, and a checker play's cubeful
 *     equity is 2 * P(win) - 1.
 *   - Bearoff (when the table is built): exact_probs5 parity and the
 *     last-checker case.
 *   - The outcome rules (outcome_rules.h): the five worked examples of
 *     docs/specs/2026-11-25-grebe-outcome-rules.md, bit for bit.
 *   - The SIMD forward pass (speed spike Task 1): within 1e-5 of nn_eval.c
 *     on every parity position (a stop rule), and bit-identical with its
 *     zero-skipping lists on and off.
 *   - Batched leaves (speed spike Task 2): batch on against off, and tile 1
 *     against tile 4, give bit-identical checker and cube results and leaf
 *     counts at 0-ply, 1-ply and reduced 2-ply, without and with the float32
 *     bearoff table. make test runs 50 positions at 0-ply and 1-ply and 5 at
 *     reduced 2-ply; make test-long (--long) runs 200 and 50.
 *   - The golden files: bgdb_eval_checker matches each bit for bit. 50
 *     positions with their fixed roll, at ply 1 and reduced 2-ply, under the
 *     default levers. make test checks 50 at ply 1 and 5 at reduced 2-ply;
 *     --long checks all 50 at both.
 *     - build/golden-checker.jsonl, under the default checker method, the
 *       leaf fold: `test_native --write-golden` wrote it on 2026-11-12, when
 *       the leaf fold became the default (Grebe cubeful checker search plan
 *       Task 4).
 *     - build/golden-checker-2026-11-11-pre-fold.jsonl, under the root
 *       method: the file written before the root split rewrote
 *       bgdb_eval_checker (speed spike Task 3), kept as the record that the
 *       root method is still the engine before the leaf fold.
 *   - The cube option (cubeful search plan Task 2): bgdb_set_options takes
 *     only the cube methods this build implements.
 *   - The horizon (cubeful search plan Task 3), under the eight
 *     CUBE_CONTEXTS: at 0-ply it equals the root method bit for bit; at
 *     1-ply and reduced 2-ply it keeps the root method's tree (the same
 *     probabilities and leaf count); at 1-ply its two values are the
 *     weighted mean of the per-roll leaf values, recomputed here with
 *     HedgeHog's money functions and the corrected match function; a
 *     certain win is +1, +2, +1, too-good. make
 *     test runs 100 positions at 0-ply and 1-ply and 10 at reduced 2-ply;
 *     --long runs 100 at reduced 2-ply.
 *   - The full recursion (cubeful search plan Task 4): up to 1-ply it equals
 *     the horizon bit for bit; at reduced 2-ply it keeps the root method's
 *     tree; a hand-built bear-off where the opponent must double the doubler
 *     out, and must redouble them out, gives -1 and -2; the opponent's
 *     double reads the flipped score.
 *   - The corrected match take point (src/match_cube.hpp, the only match
 *     cube formula): with no gammon wins it equals HedgeHog's function; at
 *     a long score its live take point is Janowski's money take point.
 *     Money play stays HedgeHog's: at 0-ply the root method equals
 *     cube_evaluate_double_jacoby bit for bit.
 *   - The cube golden file (cube adoption plan Task 1): bgdb_eval_cube under
 *     the default levers matches build/golden-cube-full.jsonl bit for bit.
 *     `test_native --write-golden-cube` wrote the file on 2026-11-09 under
 *     the full recursion with the corrected take point, before that became
 *     the default: 50 positions at 0-ply, 1-ply and reduced 2-ply, and 5 at
 *     full-width 2-ply, under five contexts (GOLDEN_CUBE_CONTEXTS). make
 *     test checks the 750 reduced lines; --long also checks the 25
 *     full-width lines. It refuses to overwrite the file.
 *   - The match take point in checker play (Grebe completeness plan Task 2),
 *     at the root and the inner nodes since 2026-11-11: with no gammon wins,
 *     match_cubeful_emg_fixed equals HedgeHog's match_cubeful_emg_jacoby; at
 *     25-away 25-away it is nearer the money cubeful equity than HedgeHog's.
 *     Money play is unchanged: the checker golden file holds money
 *     positions, and it was not re-recorded. The cube golden file was
 *     re-recorded on 2026-11-11, because its match contexts move through the
 *     inner nodes' move choice.
 *   - The two-sided bearoff table (Grebe completeness plan Task 5): the
 *     switch takes 0 and 1 only; off, the cube is searched; on, a hand-worked
 *     money cube (0.5, 1, 1), a 3-away 3-away cube from the MET, and a
 *     winning bear-off play come from the table with no search; 20 positions
 *     outside its class give the same plays and cube with the table on.
 *
 * Every test runs under the default levers unless it names others, and
 * puts the defaults back. The default cube method is the full recursion.
 *
 * test_native --parity WEIGHTS REFERENCE runs four of these tests on another
 * five-output network and nothing else: 0-ply parity, the SIMD forward pass
 * against nn_eval.c, the zero-skipping lists, and seat symmetry. WEIGHTS is
 * that network's export and REFERENCE its own parity file
 * (tools/export_net.py --net, tools/parity_reference.py --net). The other
 * tests compare against files recorded with the shipped network, so they
 * hold for it only.
 */

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "json.hpp"
#include "bgdb_engine.h"
#include "eval_puretd.h"
#include "outcome_rules.h"
#include "search_reduced.hpp"
#include "search_cube.hpp"
#include "cube/cube_decision.h"

using json = nlohmann::json;

extern "C" int bgdb_debug_explore_count (const bgdb_pos* p, int d1, int d2);
extern "C" int bgdb_debug_legal_count (const bgdb_pos* p, int d1, int d2);
extern "C" uint64_t bgdb_debug_mixed_batches (bgdb_engine* e);

static int failures = 0;

#define CHECK(cond, ...) do { if (!(cond)) { failures++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); } } while (0)

static std::vector<uint8_t> read_file (const char* path) {
  std::ifstream f(path, std::ios::binary);
  if (!f) return {};
  return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

static std::vector<json> read_jsonl (const char* path) {
  std::vector<json> rows;
  std::ifstream f(path);
  std::string line;
  while (std::getline(f, line)) if (!line.empty()) rows.push_back(json::parse(line));
  return rows;
}

// A PureTD BoardState row (points[0..23] = point 1..24, + WHITE, - BLACK;
// WHITE moves 24 -> 1) as a bgdb_pos with the row's side on roll.
static bgdb_pos pos_from_row (const json& r) {
  bgdb_pos p;
  memset(&p, 0, sizeof(p));
  int turn = r["turn"];
  for (int pt = 1; pt <= 24; pt++) {
    int v = turn == 0 ? (int)r["points"][pt - 1] : -(int)r["points"][24 - pt];
    if (v > 0) p.me[pt] = (uint8_t)v;
    if (v < 0) p.opp[pt] = (uint8_t)-v;
  }
  p.me_bar = (uint8_t)(int)r["bar"][turn];
  p.opp_bar = (uint8_t)(int)r["bar"][1 - turn];
  p.me_off = (uint8_t)(int)r["off"][turn];
  p.opp_off = (uint8_t)(int)r["off"][1 - turn];
  p.cube_value = 1;
  return p;
}

static bgdb_pos opening () {
  bgdb_pos p;
  memset(&p, 0, sizeof(p));
  p.me[24] = 2; p.me[13] = 5; p.me[8] = 3; p.me[6] = 5;
  p.opp[1] = 2; p.opp[12] = 5; p.opp[17] = 3; p.opp[19] = 5;
  p.cube_value = 1;
  return p;
}

// The levers bgdb_open sets: the full recursion is the shipped cube method.
static void set_default_levers (bgdb_engine* e) {
  bgdb_set_options(e, 1, 1, 1, 4, BGDB_CUBE_FULL);
}

static void test_parity (bgdb_engine* e, const std::vector<json>& rows) {
  double worst = 0.0;
  int bad = 0;
  for (const json& r : rows) {
    bgdb_pos p = pos_from_row(r);
    float probs[5];
    bgdb_eval_0ply(e, &p, probs);
    for (int k = 0; k < 5; k++) {
      double d = std::fabs((double)probs[k] - (double)r["probs"][k]);
      if (d > worst) worst = d;
      if (d > 1e-4) bad++;
    }
  }
  printf("0-ply parity: %zu positions, max |diff| %.3g\n", rows.size(), worst);
  CHECK(bad == 0, "0-ply parity: %d probabilities differ by more than 1e-4", bad);
}

// The SIMD pass adds each bias after the dot product, nn_eval.c before it,
// so the two differ by rounding only. More than 1e-5 is the first stop rule.
static void test_simd_vs_scalar (bgdb_engine* e, const std::vector<json>& rows) {
  double worst = 0.0;
  for (const json& r : rows) {
    bgdb_pos p = pos_from_row(r);
    float a[5], b[5];
    bgdb_set_options(e, 0, 1, 1, 4, BGDB_CUBE_FULL);
    bgdb_eval_0ply(e, &p, a);
    set_default_levers(e);
    bgdb_eval_0ply(e, &p, b);
    for (int k = 0; k < 5; k++) worst = std::max(worst, std::fabs((double)a[k] - (double)b[k]));
  }
  printf("SIMD vs scalar 0-ply: %zu positions, max |diff| %.3g\n", rows.size(), worst);
  CHECK(worst <= 1e-5, "SIMD vs scalar 0-ply: max |diff| %.3g > 1e-5", worst);
}

// ── The outcome rules ──────────────────────────────────────────────────

// n checkers of one side on that side's own point, in the perspective196
// layout: block 0 is the mover's, block 1 the opponent's, and both number
// the points as the mover does.
static void put_checkers (float* x, int side, int own_point, int n) {
  int group = side == 0 ? own_point - 1 : 24 - own_point;
  float* u = x + 98 * side + 4 * group;
  u[0] = n >= 1 ? 1.0f : 0.0f;
  u[1] = n >= 2 ? 1.0f : 0.0f;
  u[2] = n >= 3 ? 1.0f : 0.0f;
  u[3] = n >= 4 ? (float)(n - 3) * 0.5f : 0.0f;
}

static void check_outcome_rules (int example, const float* x, const float* raw, const float* want) {
  float got[5];
  bgdb_outcome_rules(x, raw, got);
  CHECK(std::memcmp(got, want, sizeof(got)) == 0, "outcome rules, example %d: got %.9g %.9g %.9g %.9g %.9g", example, got[0], got[1], got[2], got[3], got[4]);
}

// The five worked examples of docs/specs/2026-11-25-grebe-outcome-rules.md.
// Every value is exact in a float, so the comparison is bit for bit.
static void test_outcome_rules () {
  float x[196];

  // 1 and 2: the starting position. Not a race, 15 on board each.
  std::memset(x, 0, sizeof(x));
  for (int side = 0; side < 2; side++) {
    put_checkers(x, side, 24, 2);
    put_checkers(x, side, 13, 5);
    put_checkers(x, side, 8, 3);
    put_checkers(x, side, 6, 5);
  }
  const float raw1[5] = { 0.5f, 0.2f, 0.01f, 0.2f, 0.01f };
  check_outcome_rules(1, x, raw1, raw1);
  const float raw2[5] = { 0.25f, 0.5f, 0.75f, 0.875f, 0.9375f };
  const float want2[5] = { 0.25f, 0.25f, 0.25f, 0.75f, 0.75f };
  check_outcome_rules(2, x, raw2, want2);

  // 3: a race, and the opponent has borne one checker off.
  std::memset(x, 0, sizeof(x));
  put_checkers(x, 0, 6, 15);
  put_checkers(x, 1, 6, 14);
  x[98 + 97] = 1.0f / 15.0f;
  const float raw3[5] = { 0.5f, 0.25f, 0.125f, 0.25f, 0.125f };
  const float want3[5] = { 0.5f, 0.0f, 0.0f, 0.0f, 0.0f };
  check_outcome_rules(3, x, raw3, want3);

  // 4: a race with the opponent's 15 checkers on its own 13 point.
  std::memset(x, 0, sizeof(x));
  put_checkers(x, 0, 6, 15);
  put_checkers(x, 1, 13, 15);
  const float raw4[5] = { 0.875f, 0.5f, 0.125f, 0.0625f, 0.03125f };
  const float want4[5] = { 0.875f, 0.5f, 0.0f, 0.0f, 0.0f };
  check_outcome_rules(4, x, raw4, want4);

  // 5: the mover has two checkers on the bar, so it is not a race.
  std::memset(x, 0, sizeof(x));
  put_checkers(x, 0, 6, 13);
  x[96] = 1.0f;
  put_checkers(x, 1, 1, 15);
  const float raw5[5] = { 0.125f, 0.0625f, 0.03125f, 0.5f, 0.25f };
  check_outcome_rules(5, x, raw5, raw5);

  printf("outcome rules: 5 worked examples\n");
}

// Skipped terms are 0 * w, so the zero-skipping lists change no bit.
static void test_sparse_exact (bgdb_engine* e, const std::vector<json>& rows) {
  int bad = 0;
  for (const json& r : rows) {
    bgdb_pos p = pos_from_row(r);
    float a[5], b[5];
    bgdb_set_options(e, 1, 0, 1, 4, BGDB_CUBE_FULL);
    bgdb_eval_0ply(e, &p, a);
    set_default_levers(e);
    bgdb_eval_0ply(e, &p, b);
    if (std::memcmp(a, b, sizeof(a)) != 0) bad++;
  }
  printf("zero-skipping lists on vs off: %zu positions\n", rows.size());
  CHECK(bad == 0, "zero-skipping lists on vs off: %d positions differ", bad);
}

static void test_seat_symmetry (const std::vector<json>& rows, const std::vector<uint8_t>& weights) {
  PuretdEval ev;
  CHECK(puretd_open(&ev, weights.data(), weights.size()) == 0, "puretd_open");
  int bad = 0;
  for (size_t i = 0; i < rows.size(); i += 10) {
    bgdb_pos p = pos_from_row(rows[i]);
    // On-roll side as BLACK: point q on pip q, bar on 25. As WHITE: pip 25 - q, bar on 0.
    uint8_t b1[15], w1[15], b2[15], w2[15];
    int nb = 0, nw = 0;
    for (int q = 1; q <= 24; q++) {
      for (int k = 0; k < p.me[q]; k++) { b1[nb] = (uint8_t)q; w2[nb] = (uint8_t)(25 - q); nb++; }
      for (int k = 0; k < p.opp[q]; k++) { w1[nw] = (uint8_t)q; b2[nw] = (uint8_t)(25 - q); nw++; }
    }
    for (int k = 0; k < p.me_bar; k++) { b1[nb] = 25; w2[nb] = 0; nb++; }
    for (int k = 0; k < p.opp_bar; k++) { w1[nw] = 0; b2[nw] = 25; nw++; }
    while (nb < 15) { b1[nb] = 255; w2[nb] = 255; nb++; }
    while (nw < 15) { w1[nw] = 255; b2[nw] = 255; nw++; }
    EvalResult a = puretd_leaf(bg_set_state(w1, b1), BG_BLACK, &ev);
    EvalResult b = puretd_leaf(bg_set_state(w2, b2), BG_WHITE, &ev);
    if (a.win != b.win || a.gammon_win != b.gammon_win || a.gammon_loss != b.gammon_loss) bad++;
  }
  puretd_close(&ev);
  CHECK(bad == 0, "seat symmetry: %d positions differ", bad);
}

static void test_move_generation (const std::vector<json>& rows) {
  int bad = 0, checked = 0;
  for (size_t i = 0; i < rows.size(); i += 4) {
    bgdb_pos p = pos_from_row(rows[i]);
    for (int d1 = 1; d1 <= 6; d1++) {
      for (int d2 = d1; d2 <= 6; d2++) {
        int a = bgdb_debug_legal_count(&p, d1, d2);
        int b = bgdb_debug_explore_count(&p, d1, d2);
        checked++;
        if (a != (b < 0 ? 0 : b)) {
          if (bad < 5) fprintf(stderr, "  row %zu roll %d%d: ours %d, explore_delta %d\n", i, d1, d2, a, b);
          bad++;
        }
      }
    }
  }
  printf("move generation: %d position-rolls checked\n", checked);
  CHECK(bad == 0, "move generation: %d position-rolls disagree with explore_delta", bad);
}

static void test_opening_31 (bgdb_engine* e, bgdb_checker_result* out) {
  bgdb_pos p = opening();
  CHECK(bgdb_eval_checker(e, &p, 3, 1, 0, 0, out) == 0, "eval_checker 3-1");
  const bgdb_play& top = out->plays[0];
  bool ok = top.nmoves == 2 && std::strcmp(top.successor, "-b---BD-B---eE---c-e----B-") == 0;
  CHECK(ok, "opening 3-1: top play is not 8/5 6/5 (got %s)", top.successor);
}

static void test_reduced_equals_full_at_ply1 (bgdb_engine* e, const std::vector<json>& rows, bgdb_checker_result* a, bgdb_checker_result* b) {
  int bad = 0;
  for (size_t i = 0; i < rows.size() && i < 200; i += 20) {
    bgdb_pos p = pos_from_row(rows[i]);
    bgdb_eval_checker(e, &p, 5, 2, 1, 0, a);
    bgdb_eval_checker(e, &p, 5, 2, 1, 1, b);
    if (a->nplays != b->nplays) { bad++; continue; }
    for (int k = 0; k < a->nplays; k++) {
      if (std::strcmp(a->plays[k].successor, b->plays[k].successor) != 0 ||
          a->plays[k].cubeful_equity != b->plays[k].cubeful_equity) { bad++; break; }
    }
  }
  CHECK(bad == 0, "reduced vs full width at ply 1: %d positions differ", bad);
}

static void test_dmp (bgdb_engine* e, const std::vector<json>& rows, bgdb_checker_result* out) {
  int doubles = 0, bad_eq = 0;
  for (size_t i = 0; i < rows.size(); i += 25) {
    bgdb_pos p = pos_from_row(rows[i]);
    p.me_away = 1;
    p.opp_away = 1;
    bgdb_cube_result c;
    if (bgdb_eval_cube(e, &p, 0, 0, &c) == 0 && std::strncmp(c.verdict, "double", 6) == 0) doubles++;
    bgdb_eval_checker(e, &p, 6, 4, 0, 0, out);
    for (int k = 0; k < out->nplays; k++) {
      const bgdb_play& pl = out->plays[k];
      if (std::fabs(pl.cubeful_equity - (2.0f * pl.probs[0] - 1.0f)) > 1e-5f) bad_eq++;
    }
  }
  CHECK(doubles == 0, "DMP: %d cube verdicts say double", doubles);
  CHECK(bad_eq == 0, "DMP: %d checker equities are not 2 * win - 1", bad_eq);
}

struct Levers { int simd, sparse, batch, tile; };

static void set_levers (bgdb_engine* e, const Levers& l) {
  bgdb_set_options(e, l.simd, l.sparse, l.batch, l.tile, BGDB_CUBE_FULL);
}

static bool same_bits (float a, float b) {
  return std::memcmp(&a, &b, sizeof(float)) == 0;
}

static bool same_play (const bgdb_play& x, const bgdb_play& y) {
  if (x.nmoves != y.nmoves || x.eval_ply != y.eval_ply) return false;
  if (std::memcmp(x.moves, y.moves, sizeof(x.moves)) != 0 || std::strcmp(x.successor, y.successor) != 0) return false;
  for (int k = 0; k < 5; k++) if (!same_bits(x.probs[k], y.probs[k])) return false;
  return same_bits(x.cubeless_equity, y.cubeless_equity) && same_bits(x.cubeful_equity, y.cubeful_equity);
}

static bool same_checker (const bgdb_checker_result* a, const bgdb_checker_result* b) {
  if (a->nplays != b->nplays || a->leaf_calls != b->leaf_calls) return false;
  for (int k = 0; k < a->nplays; k++) if (!same_play(a->plays[k], b->plays[k])) return false;
  return true;
}

static bool same_cube (const bgdb_cube_result& a, const bgdb_cube_result& b) {
  for (int k = 0; k < 5; k++) if (!same_bits(a.probs[k], b.probs[k])) return false;
  return same_bits(a.no_double, b.no_double) && same_bits(a.double_take, b.double_take) &&
         same_bits(a.double_pass, b.double_pass) && std::strcmp(a.verdict, b.verdict) == 0 &&
         a.leaf_calls == b.leaf_calls;
}

// The fixed roll parity_native_wasm.mjs gives a parity row.
static void fixed_roll (const json& r, int* d1, int* d2) {
  int id = r["id"];
  *d1 = id % 6 + 1;
  *d2 = (id / 6) % 6 + 1;
}

// `count` parity rows spread evenly over the file, so contact, race and
// bear-off positions all take part.
static const json& spread_row (const std::vector<json>& rows, int i, int count) {
  return rows[(size_t)i * rows.size() / (size_t)count];
}

// Each lever setting in `other` against `ref`: a checker decision with the
// row's fixed roll and a cube decision at `ply`, on `count` positions.
// Returns the number of position-settings that differ in any bit.
static int compare_levers (bgdb_engine* e, const std::vector<json>& rows, int count, int ply,
                           const Levers& ref, const Levers* other, int nother,
                           bgdb_checker_result* a, bgdb_checker_result* b) {
  int bad = 0;
  for (int i = 0; i < count; i++) {
    bgdb_pos p = pos_from_row(spread_row(rows, i, count));
    int d1, d2;
    fixed_roll(spread_row(rows, i, count), &d1, &d2);
    set_levers(e, ref);
    int rc_a = bgdb_eval_checker(e, &p, d1, d2, ply, 0, a);
    bgdb_cube_result ka;
    int rk_a = bgdb_eval_cube(e, &p, ply, 0, &ka);
    for (int j = 0; j < nother; j++) {
      set_levers(e, other[j]);
      int rc_b = bgdb_eval_checker(e, &p, d1, d2, ply, 0, b);
      bgdb_cube_result kb;
      int rk_b = bgdb_eval_cube(e, &p, ply, 0, &kb);
      bool same = rc_a == rc_b && (rc_a != 0 || same_checker(a, b)) && rk_a == rk_b && (rk_a != 0 || same_cube(ka, kb));
      if (!same) bad++;
    }
  }
  set_default_levers(e);
  return bad;
}

// Batched leaves and tile heights change no bit: batch on (the defaults)
// against batch off, and against tile 1, without and with the float32
// bearoff table. With the table, some batch must hold both table rows and
// net rows, or the run did not test that case.
static void test_batch_exact (bgdb_engine* e, const std::vector<json>& rows, const std::vector<uint8_t>& t32,
                              bool longer, bgdb_checker_result* a, bgdb_checker_result* b) {
  const Levers on = {1, 1, 1, 4};
  const Levers other[2] = {{1, 1, 0, 4}, {1, 1, 1, 1}};
  const int plies[3] = {0, 1, 2};
  const int counts[3] = {longer ? 200 : 50, longer ? 200 : 50, longer ? 50 : 5};
  for (int table = 0; table < 2; table++) {
    if (table && t32.empty()) {
      printf("batch with the bearoff table: skipped (table not built)\n");
      continue;
    }
    bgdb_set_bearoff(e, table ? t32.data() : nullptr, table ? t32.size() : 0);
    uint64_t mixed0 = bgdb_debug_mixed_batches(e);
    for (int k = 0; k < 3; k++) {
      int bad = compare_levers(e, rows, counts[k], plies[k], on, other, 2, a, b);
      printf("batch on vs off, tile 4 vs 1, %s table, ply %d%s: %d positions\n",
             table ? "with" : "no", plies[k], plies[k] == 2 ? " (reduced)" : "", counts[k]);
      CHECK(bad == 0, "batch/tile exactness at ply %d, %s table: %d position-settings differ", plies[k], table ? "with" : "no", bad);
    }
    if (table) {
      uint64_t mixed = bgdb_debug_mixed_batches(e) - mixed0;
      printf("batches with both table rows and net rows: %llu\n", (unsigned long long)mixed);
      CHECK(mixed > 0, "no batch held both table rows and net rows");
    }
  }
  bgdb_set_bearoff(e, nullptr, 0);
}

// ── The golden file ─────────────────────────────────────────────────

static const char* GOLDEN = "build/golden-checker.jsonl";

// The golden file before the leaf fold became the default checker method
// (Grebe cubeful checker search plan Task 4): the root method's record.
static const char* GOLDEN_PRE_FOLD = "build/golden-checker-2026-11-11-pre-fold.jsonl";
static const int GOLDEN_COUNT = 50;

// One golden line. %.9g reads back as the same float.
static void write_golden_line (FILE* f, int row, int ply, const bgdb_checker_result* r) {
  fprintf(f, "{\"row\": %d, \"ply\": %d, \"leafCalls\": %llu, \"plays\": [", row, ply, (unsigned long long)r->leaf_calls);
  for (int k = 0; k < r->nplays; k++) {
    const bgdb_play& pl = r->plays[k];
    fprintf(f, "%s{\"moves\": [", k ? ", " : "");
    for (int m = 0; m < pl.nmoves; m++) fprintf(f, "%s[%d, %d]", m ? ", " : "", pl.moves[m][0], pl.moves[m][1]);
    fprintf(f, "], \"successor\": \"%s\", \"probs\": [", pl.successor);
    for (int j = 0; j < 5; j++) fprintf(f, "%s%.9g", j ? ", " : "", (double)pl.probs[j]);
    fprintf(f, "], \"cubeless\": %.9g, \"cubeful\": %.9g, \"evalPly\": %d}",
            (double)pl.cubeless_equity, (double)pl.cubeful_equity, pl.eval_ply);
  }
  fprintf(f, "]}\n");
}

static int write_golden (bgdb_engine* e, const std::vector<json>& rows, bgdb_checker_result* r) {
  FILE* f = fopen(GOLDEN, "w");
  if (!f) { fprintf(stderr, "cannot write %s\n", GOLDEN); return 2; }
  set_default_levers(e);
  for (int ply = 1; ply <= 2; ply++) {
    for (int i = 0; i < GOLDEN_COUNT; i++) {
      const json& row = spread_row(rows, i, GOLDEN_COUNT);
      bgdb_pos p = pos_from_row(row);
      int d1, d2;
      fixed_roll(row, &d1, &d2);
      if (bgdb_eval_checker(e, &p, d1, d2, ply, 0, r) != 0) { fclose(f); fprintf(stderr, "eval_checker failed\n"); return 2; }
      write_golden_line(f, (int)row["id"], ply, r);
    }
  }
  fclose(f);
  printf("wrote %s: %d positions at ply 1 and reduced 2-ply\n", GOLDEN, GOLDEN_COUNT);
  return 0;
}

static bool golden_matches (const json& g, const bgdb_checker_result* r) {
  if ((uint64_t)g["leafCalls"] != r->leaf_calls || (int)g["plays"].size() != r->nplays) return false;
  for (int k = 0; k < r->nplays; k++) {
    const json& gp = g["plays"][k];
    const bgdb_play& pl = r->plays[k];
    if ((int)gp["moves"].size() != pl.nmoves || gp["successor"].get<std::string>() != pl.successor || (int)gp["evalPly"] != pl.eval_ply) return false;
    for (int m = 0; m < pl.nmoves; m++) {
      if ((int)gp["moves"][m][0] != pl.moves[m][0] || (int)gp["moves"][m][1] != pl.moves[m][1]) return false;
    }
    for (int j = 0; j < 5; j++) if (!same_bits((float)(double)gp["probs"][j], pl.probs[j])) return false;
    if (!same_bits((float)(double)gp["cubeless"], pl.cubeless_equity) || !same_bits((float)(double)gp["cubeful"], pl.cubeful_equity)) return false;
  }
  return true;
}

// bgdb_eval_checker under a checker method against a golden file: the
// default against GOLDEN, and the root method against GOLDEN_PRE_FOLD, the
// record of the engine before the leaf fold.
static void test_golden (bgdb_engine* e, const std::vector<json>& rows, bool longer, bgdb_checker_result* r,
                         const char* path, int method) {
  std::vector<json> golden = read_jsonl(path);
  if (golden.empty()) {
    printf("golden file: skipped (%s missing; test_native --write-golden writes the default's)\n", path);
    return;
  }
  std::map<int, const json*> by_id;
  for (const json& row : rows) by_id[(int)row["id"]] = &row;
  set_default_levers(e);
  bgdb_set_checker_method(e, method);
  int checked[3] = {0, 0, 0}, bad = 0, r2_seen = 0;
  for (const json& g : golden) {
    int ply = g["ply"];
    // make test: every ply-1 line and every 10th reduced 2-ply line.
    if (ply == 2 && !longer && r2_seen++ % 10 != 0) continue;
    const json& row = *by_id.at((int)g["row"]);
    bgdb_pos p = pos_from_row(row);
    int d1, d2;
    fixed_roll(row, &d1, &d2);
    bgdb_eval_checker(e, &p, d1, d2, ply, 0, r);
    checked[ply]++;
    if (!golden_matches(g, r)) {
      if (bad < 5) fprintf(stderr, "  golden row %d ply %d differs\n", (int)g["row"], ply);
      bad++;
    }
  }
  bgdb_set_checker_method(e, BGDB_CHECKER_LEAF);
  printf("golden file %s, checker method %d: %d positions at ply 1, %d at reduced 2-ply\n", path, method, checked[1], checked[2]);
  CHECK(bad == 0, "golden file %s: %d decisions differ", path, bad);
}

// The cube option takes only the methods this build implements, and a
// rejected call changes no lever.
static void test_cube_option (bgdb_engine* e, const std::vector<json>& rows) {
  const int built[] = {BGDB_CUBE_ROOT, BGDB_CUBE_HORIZON, BGDB_CUBE_FULL, BGDB_CUBE_LEAF};
  // The removed flags on the full recursion: 4 and 6 the match take point,
  // 10 the per-level move choice, 18 and 50 the extra root candidates.
  const int unbuilt[] = {4, 5, 6, 10, 18, 50, 0x40, -1};
  for (int m : built) CHECK(bgdb_set_options(e, 1, 1, 1, 4, m) == 0, "cube method %d rejected", m);
  for (int m : unbuilt) CHECK(bgdb_set_options(e, 1, 1, 1, 4, m) == -1, "cube method %d accepted", m);

  // A rejected call leaves the scalar pass on: the 0-ply result stays the scalar one.
  bgdb_pos p = pos_from_row(rows[0]);
  float scalar[5], after[5];
  bgdb_set_options(e, 0, 1, 1, 4, BGDB_CUBE_FULL);
  bgdb_eval_0ply(e, &p, scalar);
  CHECK(bgdb_set_options(e, 1, 1, 1, 4, 5) == -1, "cube method 5 accepted");
  bgdb_eval_0ply(e, &p, after);
  CHECK(std::memcmp(scalar, after, sizeof(scalar)) == 0, "a rejected cube method changed the levers");
  set_default_levers(e);
  printf("cube option: methods 0, 1 and 2 accepted; 3, 4, 6, 10, 18, 50, 0x40 and -1 rejected\n");
}

// ── The cube golden file ────────────────────────────────────────────

// The cube contexts the cube tests use. The doubler is the on-roll side.
// "5a7a" is the doubler 5-away and the opponent 7-away; "pc-" is a
// post-Crawford score (one side 1-away, no Crawford game).
struct CubeContext {
  const char* name;
  int cube_value, cube_owner, me_away, opp_away, jacoby;
};

static const CubeContext CUBE_CONTEXTS[] = {
  {"money-jacoby", 1, 0, 0, 0, 1},
  {"money-no-jacoby", 1, 0, 0, 0, 0},
  {"money-owned-2", 2, 1, 0, 0, 0},
  {"5a7a", 1, 0, 5, 7, 0},
  {"2a4a", 1, 0, 2, 4, 0},
  {"pc-1a3a", 1, 0, 1, 3, 0},
  {"pc-3a1a", 1, 0, 3, 1, 0},
  {"5a7a-owned-2", 2, 1, 5, 7, 0},
};

// The five contexts of the cube golden file (cubeful search plan Task 2).
static const char* GOLDEN_CUBE_CONTEXTS[] = {"money-jacoby", "money-owned-2", "5a7a", "2a4a", "5a7a-owned-2"};

static const CubeContext& cube_context (const std::string& name) {
  for (const CubeContext& c : CUBE_CONTEXTS) if (name == c.name) return c;
  fprintf(stderr, "unknown cube context %s\n", name.c_str());
  exit(2);
}

// A parity row as a cube decision under a context, at the launch cube
// efficiency.
static bgdb_pos cube_pos (const json& row, const CubeContext& c) {
  bgdb_pos p = pos_from_row(row);
  p.cube_value = c.cube_value;
  p.cube_owner = c.cube_owner;
  p.me_away = c.me_away;
  p.opp_away = c.opp_away;
  p.jacoby = c.jacoby;
  p.cube_efficiency = 0.76f;
  return p;
}

// The kept method, the full recursion with the corrected take point,
// written by --write-golden-cube on 2026-11-09 before the cube adoption
// plan made it the default and removed the exploration levers.
static const char* GOLDEN_CUBE_FULL = "build/golden-cube-full.jsonl";

// The golden positions also searched at full-width 2-ply: every 10th of the
// GOLDEN_COUNT, so 5.
static const int GOLDEN_CUBE_FULL_WIDTH_STEP = 10;

static void write_golden_cube_line (FILE* f, int row, int ply, int full_width, const char* context, const bgdb_cube_result& r) {
  fprintf(f, "{\"row\": %d, \"ply\": %d, \"fullWidth\": %d, \"context\": \"%s\", \"leafCalls\": %llu, \"probs\": [",
          row, ply, full_width, context, (unsigned long long)r.leaf_calls);
  for (int j = 0; j < 5; j++) fprintf(f, "%s%.9g", j ? ", " : "", (double)r.probs[j]);
  fprintf(f, "], \"noDouble\": %.9g, \"doubleTake\": %.9g, \"doublePass\": %.9g, \"verdict\": \"%s\"}\n",
          (double)r.no_double, (double)r.double_take, (double)r.double_pass, r.verdict);
}

// One golden cube line: the decision under the levers set now.
static bool golden_cube_line (FILE* f, bgdb_engine* e, const json& row, const char* name, int ply, int full_width) {
  bgdb_pos p = cube_pos(row, cube_context(name));
  bgdb_cube_result r;
  if (bgdb_eval_cube(e, &p, ply, full_width, &r) != 0) return false;
  write_golden_cube_line(f, (int)row["id"], ply, full_width, name, r);
  return true;
}

// bgdb_eval_cube under the default levers (the full recursion with the
// corrected take point; cube 6 when the file was written): 50 parity
// positions at 0-ply, 1-ply and reduced 2-ply, and 5 of them at full-width
// 2-ply, under the five golden contexts. 775 lines. Refuses to overwrite
// the file: it is the record of the kept method.
static int write_golden_cube (bgdb_engine* e, const std::vector<json>& rows) {
  if (FILE* old = fopen(GOLDEN_CUBE_FULL, "r")) {
    fclose(old);
    fprintf(stderr, "%s exists: it is the record of the kept cube method, so it is never rewritten. Delete it by hand to write it again.\n", GOLDEN_CUBE_FULL);
    return 2;
  }
  FILE* f = fopen(GOLDEN_CUBE_FULL, "w");
  if (!f) { fprintf(stderr, "cannot write %s\n", GOLDEN_CUBE_FULL); return 2; }
  set_default_levers(e);
  int lines = 0;
  for (int ply = 0; ply <= 2; ply++) {
    for (const char* name : GOLDEN_CUBE_CONTEXTS) {
      for (int i = 0; i < GOLDEN_COUNT; i++) {
        if (!golden_cube_line(f, e, spread_row(rows, i, GOLDEN_COUNT), name, ply, 0)) { fclose(f); fprintf(stderr, "eval_cube failed\n"); return 2; }
        lines++;
      }
    }
  }
  for (const char* name : GOLDEN_CUBE_CONTEXTS) {
    for (int i = 0; i < GOLDEN_COUNT; i += GOLDEN_CUBE_FULL_WIDTH_STEP) {
      if (!golden_cube_line(f, e, spread_row(rows, i, GOLDEN_COUNT), name, 2, 1)) { fclose(f); fprintf(stderr, "eval_cube failed\n"); return 2; }
      lines++;
    }
  }
  fclose(f);
  printf("wrote %s: %d lines, %d positions at 0-ply, 1-ply and reduced 2-ply and %d at full-width 2-ply under %d contexts\n",
         GOLDEN_CUBE_FULL, lines, GOLDEN_COUNT, GOLDEN_COUNT / GOLDEN_CUBE_FULL_WIDTH_STEP,
         (int)(sizeof(GOLDEN_CUBE_CONTEXTS) / sizeof(GOLDEN_CUBE_CONTEXTS[0])));
  return 0;
}

static bool golden_cube_matches (const json& g, const bgdb_cube_result& r) {
  if ((uint64_t)g["leafCalls"] != r.leaf_calls || g["verdict"].get<std::string>() != r.verdict) return false;
  for (int j = 0; j < 5; j++) if (!same_bits((float)(double)g["probs"][j], r.probs[j])) return false;
  return same_bits((float)(double)g["noDouble"], r.no_double) && same_bits((float)(double)g["doubleTake"], r.double_take) &&
         same_bits((float)(double)g["doublePass"], r.double_pass);
}

// bgdb_eval_cube under the default levers against the file written before
// the refactor: bit for bit. make test checks every reduced line; --long
// also checks the full-width lines.
static void test_golden_cube (bgdb_engine* e, const std::vector<json>& rows, bool longer) {
  std::vector<json> golden = read_jsonl(GOLDEN_CUBE_FULL);
  if (golden.empty()) {
    printf("cube golden file: skipped (%s missing; test_native --write-golden-cube writes it)\n", GOLDEN_CUBE_FULL);
    return;
  }
  std::map<int, const json*> by_id;
  for (const json& row : rows) by_id[(int)row["id"]] = &row;
  set_default_levers(e);
  int checked[3] = {0, 0, 0}, checked_fw = 0, skipped_fw = 0, bad = 0;
  for (const json& g : golden) {
    int ply = g["ply"];
    int full_width = g["fullWidth"];
    if (full_width && !longer) {
      skipped_fw++;
      continue;
    }
    bgdb_pos p = cube_pos(*by_id.at((int)g["row"]), cube_context(g["context"].get<std::string>()));
    bgdb_cube_result r;
    int rc = bgdb_eval_cube(e, &p, ply, full_width, &r);
    if (full_width) checked_fw++;
    else checked[ply]++;
    if (rc != 0 || !golden_cube_matches(g, r)) {
      if (bad < 5) fprintf(stderr, "  cube golden row %d ply %d%s %s differs\n", (int)g["row"], ply, full_width ? " full-width" : "",
                           g["context"].get<std::string>().c_str());
      bad++;
    }
  }
  printf("cube golden file: %d decisions at 0-ply, %d at 1-ply, %d at reduced 2-ply, %d at full-width 2-ply%s\n",
         checked[0], checked[1], checked[2], checked_fw, skipped_fw ? " (the full-width lines run under --long)" : "");
  CHECK(bad == 0, "cube golden file: %d decisions differ", bad);
}

// ── The horizon (stage 1) ───────────────────────────────────────────

static void set_cube_method (bgdb_engine* e, int method) {
  bgdb_set_options(e, 1, 1, 1, 4, method);
}

// One cube decision under a method; the levers go back to the defaults.
static int eval_cube_with (bgdb_engine* e, int method, const bgdb_pos& p, int ply, bgdb_cube_result* out) {
  set_cube_method(e, method);
  int rc = bgdb_eval_cube(e, &p, ply, 0, out);
  set_default_levers(e);
  return rc;
}

static bool same_tree (const bgdb_cube_result& a, const bgdb_cube_result& b) {
  for (int k = 0; k < 5; k++) if (!same_bits(a.probs[k], b.probs[k])) return false;
  return a.leaf_calls == b.leaf_calls;
}

// At 0-ply the root is the only leaf, so the horizon must give the root
// method's three equities, verdict, probabilities and leaf count bit for
// bit. At 1-ply and reduced 2-ply it must keep the root method's tree.
static void test_horizon_identities (bgdb_engine* e, const std::vector<json>& rows, bool longer) {
  // The search's cube methods are compared here, so the two-sided table,
  // which would answer a short bear-off for every method, is off.
  bgdb_set_bearoff_ts(e, 0);
  const int count = 100;
  const int counts[3] = {count, count, longer ? count : 10};
  for (int ply = 0; ply <= 2; ply++) {
    int bad = 0, decisions = 0;
    for (int i = 0; i < counts[ply]; i++) {
      const json& row = spread_row(rows, i * count / counts[ply], count);
      for (const CubeContext& c : CUBE_CONTEXTS) {
        bgdb_pos p = cube_pos(row, c);
        bgdb_cube_result a, b;
        int ra = eval_cube_with(e, BGDB_CUBE_ROOT, p, ply, &a);
        int rb = eval_cube_with(e, BGDB_CUBE_HORIZON, p, ply, &b);
        decisions++;
        bool ok = ra == 0 && rb == 0 && (ply == 0 ? same_cube(a, b) : same_tree(a, b));
        if (!ok) {
          if (bad < 5) fprintf(stderr, "  row %d %s ply %d: horizon differs from the root method\n", (int)row["id"], c.name, ply);
          bad++;
        }
      }
    }
    printf("horizon vs root method, ply %d%s: %d decisions, %s\n", ply, ply == 2 ? " (reduced)" : "", decisions,
           ply == 0 ? "every bit" : "the same probabilities and leaf count");
    CHECK(bad == 0, "horizon vs root method at ply %d: %d decisions differ", ply, bad);
  }
  set_default_levers(e);
  bgdb_set_bearoff_ts(e, 1);
}

// The test's own BoardState for a bgdb_pos, the doubler as BLACK: point q
// on pip q, the doubler's bar on 25, the opponent's on 0.
static BoardState state_of (const bgdb_pos& p) {
  uint8_t black[15], white[15];
  int nb = 0, nw = 0;
  for (int q = 1; q <= 24; q++) {
    for (int k = 0; k < p.me[q]; k++) black[nb++] = (uint8_t)q;
    for (int k = 0; k < p.opp[q]; k++) white[nw++] = (uint8_t)q;
  }
  for (int k = 0; k < p.me_bar; k++) black[nb++] = 25;
  for (int k = 0; k < p.opp_bar; k++) white[nw++] = 0;
  while (nb < 15) black[nb++] = 255;
  while (nw < 15) white[nw++] = 255;
  return bg_set_state(white, black);
}

// At 1-ply the horizon's two values are the weighted mean over the 21
// rolls of the leaf values of each roll's chosen child. This recomputes
// the chosen child with eval_children_0ply and best_child, and its values
// with HedgeHog's money functions and the corrected match function
// (match_cube.hpp), independently of search_cube.hpp. Money is
// compared in equity, match play in match-winning chances; tolerance 1e-6.
// The root method does not pass this in general: Janowski's formula is not
// linear.
static void test_horizon_per_roll_mean (bgdb_engine* e, const std::vector<json>& rows, const std::vector<uint8_t>& weights) {
  // The search's cube methods are compared here, so the two-sided table,
  // which would answer a short bear-off for every method, is off.
  bgdb_set_bearoff_ts(e, 0);
  PuretdEval ev;
  CHECK(puretd_open(&ev, weights.data(), weights.size()) == 0, "puretd_open");
  const char* contexts[] = {"money-no-jacoby", "money-owned-2", "5a7a"};
  const float x = 0.76f;
  double worst = 0.0, worst_root = 0.0;
  int bad = 0, checked = 0;
  for (const char* name : contexts) {
    const CubeContext& c = cube_context(name);
    const bool match = c.me_away > 0;
    for (int i = 0; i < 20; i++) {
      const json& row = spread_row(rows, i, 20);
      bgdb_pos p = cube_pos(row, c);
      CubeState cube = {(uint8_t)c.cube_value, c.cube_owner ? CUBE_OWNED_BY_BLACK : CUBE_CENTERED};
      CubeOwnership own = cube_ownership_for_player(&cube, BG_BLACK);
      CubeMatchScore score = cube_score_from_aways(c.me_away > 0 ? c.me_away : 1, c.opp_away > 0 ? c.opp_away : 1);
      EquityMatchContext emc = {c.me_away, c.opp_away, c.cube_value};
      bgdb::SearchParams sp;
      sp.leaf = &puretd_leaf;
      sp.batch = &puretd_leaf_batch;
      sp.eval_ctx = &ev;
      sp.root_color = BG_BLACK;
      sp.cube = &cube;
      sp.cube_efficiency = x;
      sp.match_ctx = match ? &emc : nullptr;
      sp.full_width = 0;

      BoardState state = state_of(p);
      std::vector<BoardState> succ(MAX_SUCCESSOR_STATES);
      std::vector<EvalResult> children(MAX_SUCCESSOR_STATES);
      double nd = 0.0, dt = 0.0, total = 0.0;
      for (int d1 = 1; d1 <= 6; d1++) {
        for (int d2 = d1; d2 <= 6; d2++) {
          double w = d1 == d2 ? 1.0 : 2.0;
          int n = explore_delta(state, BG_BLACK, (uint8_t)d1, (uint8_t)d2, succ.data());
          EvalResult child;
          if (n <= 0) {
            bgdb::eval_children_0ply(sp, &state, 1, BG_WHITE, &child);
          } else {
            bgdb::eval_children_0ply(sp, succ.data(), n, BG_WHITE, children.data());
            child = children[bgdb::best_child(sp, children.data(), n, BG_BLACK)];
          }
          float v_nd, v_dt;
          if (match) {
            v_nd = bgdb::match_cubeful_mwc_fixed(&child, x, &score, c.cube_value, own);
            v_dt = bgdb::match_cubeful_mwc_fixed(&child, x, &score, 2 * c.cube_value, EQUITY_OPPONENT_OWNS);
          } else {
            v_nd = cubeful_equity_by_ownership_jacoby(&child, x, own, c.jacoby);
            v_dt = 2.0f * cubeful_equity_by_ownership(&child, x, EQUITY_OPPONENT_OWNS);
          }
          nd += w * v_nd;
          dt += w * v_dt;
          total += w;
        }
      }
      nd /= total;
      dt /= total;

      // The engine's answers, back in the values' own units.
      bgdb_cube_result hz, root;
      eval_cube_with(e, BGDB_CUBE_HORIZON, p, 1, &hz);
      eval_cube_with(e, BGDB_CUBE_ROOT, p, 1, &root);
      auto units = [&](float v) {
        if (!match) return (double)v;
        float lo, hi;
        match_emg_anchors(&score, c.cube_value, &lo, &hi);
        return (double)lo + ((double)v + 1.0) * ((double)hi - (double)lo) / 2.0;
      };
      double d = std::max(std::fabs(units(hz.no_double) - nd), std::fabs(units(hz.double_take) - dt));
      double d_root = std::max(std::fabs(units(root.no_double) - nd), std::fabs(units(root.double_take) - dt));
      worst = std::max(worst, d);
      worst_root = std::max(worst_root, d_root);
      checked++;
      if (d > 1e-6) {
        if (bad < 5) fprintf(stderr, "  row %d %s: horizon %.7g/%.7g, per-roll mean %.7g/%.7g\n", (int)row["id"], name,
                             units(hz.no_double), units(hz.double_take), nd, dt);
        bad++;
      }
    }
  }
  puretd_close(&ev);
  printf("horizon at 1-ply = the per-roll mean of the leaf values: %d decisions, max |diff| %.3g (the root method: %.3g)\n",
         checked, worst, worst_root);
  CHECK(bad == 0, "horizon at 1-ply: %d decisions differ from the per-roll mean by more than 1e-6", bad);
  set_default_levers(e);
  bgdb_set_bearoff_ts(e, 1);
}

// A certain win at money, no Jacoby, cube centered: the doubler bears off
// the last checker with every roll, and the opponent has a checker off, so
// no gammon. At 1-ply: no double +1, double/take +2, double/pass +1,
// too-good. This checks only the finished-game path: the root method gives
// the same answer, because every leaf is the same finished game.
static void test_horizon_certain_win (bgdb_engine* e) {
  // The search's cube methods are compared here, so the two-sided table,
  // which would answer a short bear-off for every method, is off.
  bgdb_set_bearoff_ts(e, 0);
  bgdb_pos p;
  memset(&p, 0, sizeof(p));
  p.me[1] = 1;
  p.opp[24] = 2;
  p.cube_value = 1;
  p.cube_efficiency = 0.76f;
  for (int method : {BGDB_CUBE_ROOT, BGDB_CUBE_HORIZON}) {
    bgdb_cube_result r;
    int rc = eval_cube_with(e, method, p, 1, &r);
    bool ok = rc == 0 && r.no_double == 1.0f && r.double_take == 2.0f && r.double_pass == 1.0f &&
              std::strcmp(r.verdict, "too-good") == 0;
    CHECK(ok, "certain win, method %d: %g / %g / %g %s", method, r.no_double, r.double_take, r.double_pass, r.verdict);
  }
  printf("certain win at 1-ply: +1 / +2 / +1, too-good, under both methods\n");
  set_default_levers(e);
  bgdb_set_bearoff_ts(e, 1);
}

// ── The full recursion (stage 2) ────────────────────────────────────

// Up to 1-ply every node below the root is a leaf, so no inner cube
// decision exists and the full recursion must equal the horizon bit for
// bit. At reduced 2-ply it must keep the root method's tree.
static void test_full_identities (bgdb_engine* e, const std::vector<json>& rows, bool longer) {
  // The search's cube methods are compared here, so the two-sided table,
  // which would answer a short bear-off for every method, is off.
  bgdb_set_bearoff_ts(e, 0);
  const int count = 100;
  const int counts[3] = {count, count, longer ? count : 10};
  for (int ply = 0; ply <= 2; ply++) {
    int bad = 0, decisions = 0;
    for (int i = 0; i < counts[ply]; i++) {
      const json& row = spread_row(rows, i * count / counts[ply], count);
      for (const CubeContext& c : CUBE_CONTEXTS) {
        bgdb_pos p = cube_pos(row, c);
        bgdb_cube_result a, b;
        int ra = eval_cube_with(e, ply <= 1 ? BGDB_CUBE_HORIZON : BGDB_CUBE_ROOT, p, ply, &a);
        int rb = eval_cube_with(e, BGDB_CUBE_FULL, p, ply, &b);
        decisions++;
        bool ok = ra == 0 && rb == 0 && (ply <= 1 ? same_cube(a, b) : same_tree(a, b));
        if (!ok) {
          if (bad < 5) fprintf(stderr, "  row %d %s ply %d: the full recursion differs\n", (int)row["id"], c.name, ply);
          bad++;
        }
      }
    }
    printf("full recursion vs %s, ply %d%s: %d decisions, %s\n", ply <= 1 ? "horizon" : "root method", ply,
           ply == 2 ? " (reduced)" : "", decisions, ply <= 1 ? "every bit" : "the same probabilities and leaf count");
    CHECK(bad == 0, "full recursion at ply %d: %d decisions differ", ply, bad);
  }
  bgdb_pos p = cube_pos(rows[0], CUBE_CONTEXTS[0]);
  bgdb_cube_result r;
  CHECK(eval_cube_with(e, BGDB_CUBE_FULL, p, BGDB_FULL_MAX_PLY + 1, &r) == -1, "full recursion above ply %d accepted", BGDB_FULL_MAX_PLY);
  set_default_levers(e);
  bgdb_set_bearoff_ts(e, 1);
}

// A money bear-off, cube centered, no gammon for either side (both have
// checkers off). The doubler has 6 checkers on the 1-point, so every roll
// leaves 2 or 4 and none finishes. The opponent has checkers on its 3- and
// 1-points and bears both off with 34 rolls of 36. After each of the
// doubler's rolls the opponent on roll is a large favorite, so at reduced
// 2-ply under the full recursion:
//   - no double: every depth-1 node is the opponent's double and the
//     doubler's pass, so the value is -1;
//   - double/take: the opponent owns the 2-cube, and every depth-1 node is
//     the opponent's redouble and the doubler's pass, so the value is -2.
// The horizon averages Janowski values instead, so it gives more than -1
// and more than -2.
static void test_full_forced_doubles (bgdb_engine* e) {
  // The search's cube methods are compared here, so the two-sided table,
  // which would answer a short bear-off for every method, is off.
  bgdb_set_bearoff_ts(e, 0);
  bgdb_pos p;
  memset(&p, 0, sizeof(p));
  p.me[1] = 6;
  p.opp[22] = 1;    // the opponent's 3-point
  p.opp[24] = 1;    // the opponent's 1-point
  p.cube_value = 1;
  p.cube_efficiency = 0.76f;
  bgdb_cube_result full, hz;
  int rf = eval_cube_with(e, BGDB_CUBE_FULL, p, 2, &full);
  int rh = eval_cube_with(e, BGDB_CUBE_HORIZON, p, 2, &hz);
  printf("forced doubles at reduced 2-ply: full %.7f / %.7f, horizon %.7f / %.7f (no double / double/take), doubler wins %.3f\n",
         full.no_double, full.double_take, hz.no_double, hz.double_take, full.probs[0]);
  CHECK(rf == 0 && std::fabs(full.no_double + 1.0f) <= 1e-6f, "forced doubles: full no double %.7f, expected -1", full.no_double);
  CHECK(rf == 0 && std::fabs(full.double_take + 2.0f) <= 1e-6f, "forced doubles: full double/take %.7f, expected -2", full.double_take);
  CHECK(rh == 0 && hz.no_double > -1.0f && hz.double_take > -2.0f, "forced doubles: the horizon gives %.7f / %.7f", hz.no_double, hz.double_take);
  set_default_levers(e);
  bgdb_set_bearoff_ts(e, 1);
}

// The leaf decision (BGDB_CUBE_LEAF; Grebe completeness plan Task 6b):
//   - at 0-ply the root is the only node and makes no decision here, so the
//     leaf decision equals the full recursion bit for bit;
//   - at 1-ply and reduced 2-ply it keeps the full recursion's tree: the
//     same probabilities and leaf count;
//   - it changes some cube values at 1 and 2-ply, or the lever does nothing;
//   - in test_full_forced_doubles' bear-off at 1-ply, every leaf is the
//     opponent's double and the doubler's pass, so no double is -1 and
//     double/take -2: the values the full recursion reaches only at 2-ply.
static void test_leaf_decision (bgdb_engine* e, const std::vector<json>& rows) {
  bgdb_set_bearoff_ts(e, 0);
  const int count = 40;
  for (int ply = 0; ply <= 2; ply++) {
    int bad = 0, changed = 0, decisions = 0;
    for (int i = 0; i < (ply == 2 ? 10 : count); i++) {
      const json& row = spread_row(rows, i, count);
      for (const CubeContext& c : CUBE_CONTEXTS) {
        bgdb_pos p = cube_pos(row, c);
        bgdb_cube_result a, b;
        int ra = eval_cube_with(e, BGDB_CUBE_FULL, p, ply, &a);
        int rb = eval_cube_with(e, BGDB_CUBE_LEAF, p, ply, &b);
        decisions++;
        bool ok = ra == 0 && rb == 0 && (ply == 0 ? same_cube(a, b) : same_tree(a, b));
        if (!ok) {
          if (bad < 5) fprintf(stderr, "  row %d %s ply %d: the leaf decision breaks an identity\n", (int)row["id"], c.name, ply);
          bad++;
        }
        if (ply > 0 && !same_cube(a, b)) changed++;
      }
    }
    printf("leaf decision vs full recursion, ply %d: %d decisions, %s; %d values changed\n", ply, decisions,
           ply == 0 ? "every bit" : "the same probabilities and leaf count", changed);
    CHECK(bad == 0, "leaf decision at ply %d: %d decisions break an identity", ply, bad);
    if (ply > 0) CHECK(changed > 0, "leaf decision at ply %d changes no value", ply);
  }

  bgdb_pos p;
  memset(&p, 0, sizeof(p));
  p.me[1] = 6;
  p.opp[22] = 1;
  p.opp[24] = 1;
  p.cube_value = 1;
  p.cube_efficiency = 0.76f;
  bgdb_cube_result leaf;
  int rl = eval_cube_with(e, BGDB_CUBE_LEAF, p, 1, &leaf);
  printf("forced doubles at 1-ply under the leaf decision: %.7f / %.7f (no double / double/take)\n", leaf.no_double, leaf.double_take);
  CHECK(rl == 0 && std::fabs(leaf.no_double + 1.0f) <= 1e-6f, "leaf decision forced doubles: no double %.7f, expected -1", leaf.no_double);
  CHECK(rl == 0 && std::fabs(leaf.double_take + 2.0f) <= 1e-6f, "leaf decision forced doubles: double/take %.7f, expected -2", leaf.double_take);
  CHECK(eval_cube_with(e, BGDB_CUBE_LEAF, p, BGDB_FULL_MAX_PLY + 1, &leaf) == -1, "leaf decision above ply %d accepted", BGDB_FULL_MAX_PLY);
  set_default_levers(e);
  bgdb_set_bearoff_ts(e, 1);
}

// The opponent's availability check reads the score from the opponent's
// side. Post-Crawford with the doubler 3-away and the opponent 1-away, the
// opponent is the leader and never doubles. With the doubler's own score
// HedgeHog's rule would answer yes, the bug the flip prevents. At 5-away
// 7-away the opponent may double a centered cube.
static void test_full_opponent_may_double () {
  CubeState centered = {1, CUBE_CENTERED};
  bgdb::CubeLevel level = {1, CUBE_CENTERED};
  CubeMatchScore pc = cube_score_from_aways(3, 1);
  bgdb::CubeLeafCtx leader = bgdb::cube_leaf_ctx(centered, &pc, 0.76f, 0, BG_BLACK);
  CubeMatchScore open = cube_score_from_aways(5, 7);
  bgdb::CubeLeafCtx open_ctx = bgdb::cube_leaf_ctx(centered, &open, 0.76f, 0, BG_BLACK);
  CHECK(!bgdb::may_double(leader, level, BG_WHITE), "post-Crawford 3-away 1-away: the 1-away opponent may double");
  CHECK(cube_can_double_at_score(&centered, BG_WHITE, &pc, CUBE_MAX_VALUE), "the unflipped score no longer shows the bug this test guards");
  CHECK(bgdb::may_double(leader, level, BG_BLACK), "post-Crawford 3-away 1-away: the 3-away doubler may not double");
  CHECK(bgdb::may_double(open_ctx, level, BG_WHITE), "5-away 7-away: the opponent may not double a centered cube");
  printf("the opponent's double reads the flipped score: post-Crawford leader no, 5-away 7-away yes\n");
}

// ── The checker methods (Grebe cubeful checker search plan, Task 1) ──

// Contact: some opponent checker is still behind some checker of the side
// on roll (the bars count as 0 and 25).
static bool is_contact (const bgdb_pos& p) {
  int max_me = p.me_bar ? 25 : 0, min_opp = p.opp_bar ? 0 : 26;
  for (int q = 1; q <= 24; q++) {
    if (p.me[q] && q > max_me) max_me = q;
    if (p.opp[q] && q < min_opp) min_opp = q;
  }
  return min_opp < max_me;
}

// `count` contact parity rows, spread over the file.
static std::vector<const json*> contact_rows (const std::vector<json>& rows, int count) {
  std::vector<const json*> all, out;
  for (const json& r : rows) if (is_contact(pos_from_row(r))) all.push_back(&r);
  for (int i = 0; i < count && !all.empty(); i++) out.push_back(all[(size_t)i * all.size() / (size_t)count]);
  return out;
}

// One checker decision under a checker method; the method goes back to the
// default, the leaf fold.
static int eval_checker_with (bgdb_engine* e, int method, const bgdb_pos& p, int d1, int d2, int ply, bgdb_checker_result* out) {
  bgdb_set_checker_method(e, method);
  int rc = bgdb_eval_checker(e, &p, d1, d2, ply, 0, out);
  bgdb_set_checker_method(e, BGDB_CHECKER_LEAF);
  return rc;
}

// The play with this successor, or null.
static const bgdb_play* play_by_successor (const bgdb_checker_result* r, const char* successor) {
  for (int k = 0; k < r->nplays; k++) if (!std::strcmp(r->plays[k].successor, successor)) return &r->plays[k];
  return nullptr;
}

// Each play of b has a's probabilities, cubeless equity and ply, bit for
// bit, and the leaf count is a's. The ranking and cubeful equity may differ.
static bool same_checker_tree (const bgdb_checker_result* a, const bgdb_checker_result* b) {
  if (a->nplays != b->nplays || a->leaf_calls != b->leaf_calls) return false;
  for (int k = 0; k < b->nplays; k++) {
    const bgdb_play* x = play_by_successor(a, b->plays[k].successor);
    if (!x || x->eval_ply != b->plays[k].eval_ply || !same_bits(x->cubeless_equity, b->plays[k].cubeless_equity)) return false;
    for (int j = 0; j < 5; j++) if (!same_bits(x->probs[j], b->plays[k].probs[j])) return false;
  }
  return true;
}

// The checker contexts: the cube centered, owned by the mover, and owned by
// the opponent, in money and at 5-away 7-away.
static const CubeContext CHECKER_CONTEXTS[] = {
  {"money-jacoby", 1, 0, 0, 0, 1},
  {"money-owned-2", 2, 1, 0, 0, 0},
  {"money-opp-owned-2", 2, -1, 0, 0, 0},
  {"5a7a", 1, 0, 5, 7, 0},
  {"5a7a-owned-2", 2, 1, 5, 7, 0},
  {"5a7a-opp-owned-2", 2, -1, 5, 7, 0},
};

// A play's successor in the opponent's view: the opponent on roll, the cube
// owner and the score flipped.
static bgdb_pos mirror_successor (const bgdb_play& pl, const bgdb_pos& p) {
  bgdb_pos m;
  memset(&m, 0, sizeof(m));
  const char* s = pl.successor;
  for (int i = 1; i <= 24; i++) {
    char ch = s[i];
    if (ch >= 'A' && ch <= 'Z') m.opp[25 - i] = (uint8_t)(ch - 'A' + 1);
    else if (ch >= 'a' && ch <= 'z') m.me[25 - i] = (uint8_t)(ch - 'a' + 1);
  }
  m.me_bar = s[0] == '-' ? 0 : (uint8_t)(s[0] - 'a' + 1);
  m.opp_bar = s[25] == '-' ? 0 : (uint8_t)(s[25] - 'A' + 1);
  m.cube_value = p.cube_value;
  m.cube_owner = -p.cube_owner;
  m.me_away = p.opp_away;
  m.opp_away = p.me_away;
  m.crawford = p.crawford;
  m.jacoby = p.jacoby;
  m.cube_efficiency = p.cube_efficiency;
  return m;
}

// An EMG equity back to match-winning chances, on the anchors of a side
// `my_away` and `opp_away`.
static float emg_to_mwc (float emg, int my_away, int opp_away, int cube_value) {
  CubeMatchScore score = cube_score_from_aways(my_away, opp_away);
  float lo, hi;
  match_emg_anchors(&score, cube_value, &lo, &hi);
  return (emg + 1.0f) * 0.5f * (hi - lo) + lo;
}

// What every checker method keeps: the probabilities, cubeless equity and
// leaf count of the root method, bit for bit, at 1-ply and reduced 2-ply,
// on 20 contact positions under every checker context (5 at reduced 2-ply
// in make test, 20 in make test-long). At 1-ply FULL
// equals FOLD bit for bit under all three owners; LEAF equals FULL when the
// opponent owns the cube, and differs from it somewhere on a centered cube.
static void test_checker_methods (bgdb_engine* e, const std::vector<json>& rows, bool longer, bgdb_checker_result* a, bgdb_checker_result* b) {
  bgdb_set_bearoff_ts(e, 0);
  std::vector<const json*> contact = contact_rows(rows, 20);
  int tree_bad = 0, full_bad = 0, leaf_bad = 0, leaf_changed = 0, value_changed = 0, decisions = 0;
  for (int ply = 1; ply <= 2; ply++) {
    const int count = ply == 2 && !longer ? 5 : (int)contact.size();
    for (int ci = 0; ci < count; ci++) {
      const json* row = contact[(size_t)ci * contact.size() / (size_t)count];
      int d1, d2;
      fixed_roll(*row, &d1, &d2);
      for (const CubeContext& c : CHECKER_CONTEXTS) {
        bgdb_pos p = cube_pos(*row, c);
        p.cube_owner = c.cube_owner;
        CHECK(eval_checker_with(e, BGDB_CHECKER_ROOT, p, d1, d2, ply, a) == 0, "checker root method failed");
        bgdb_checker_result* m[5] = {nullptr, nullptr, nullptr, nullptr, nullptr};
        for (int method = BGDB_CHECKER_HORIZON; method <= BGDB_CHECKER_LEAF; method++) {
          m[method] = (bgdb_checker_result*)malloc(sizeof(bgdb_checker_result));
          CHECK(eval_checker_with(e, method, p, d1, d2, ply, m[method]) == 0, "checker method %d failed", method);
          decisions++;
          if (!same_checker_tree(a, m[method])) {
            if (tree_bad < 5) fprintf(stderr, "  row %d %s ply %d method %d: the tree differs from the root method\n", (int)(*row)["id"], c.name, ply, method);
            tree_bad++;
          }
          if (!same_checker(a, m[method])) value_changed++;
        }
        if (ply == 1 && !same_checker(m[BGDB_CHECKER_FOLD], m[BGDB_CHECKER_FULL])) {
          if (full_bad < 5) fprintf(stderr, "  row %d %s: FULL differs from FOLD at 1-ply\n", (int)(*row)["id"], c.name);
          full_bad++;
        }
        if (ply == 1 && c.cube_owner == -1 && !same_checker(m[BGDB_CHECKER_FULL], m[BGDB_CHECKER_LEAF])) {
          if (leaf_bad < 5) fprintf(stderr, "  row %d %s: LEAF differs from FULL at 1-ply with the opponent's cube\n", (int)(*row)["id"], c.name);
          leaf_bad++;
        }
        if (ply == 1 && c.cube_owner == 0 && !same_checker(m[BGDB_CHECKER_FULL], m[BGDB_CHECKER_LEAF])) leaf_changed++;
        for (bgdb_checker_result* r : m) free(r);
      }
    }
  }
  printf("checker methods: %d decisions on %d contact positions at 1-ply and %d at reduced 2-ply, the root method's probabilities and leaf count; %d values changed\n",
         decisions, (int)contact.size(), longer ? (int)contact.size() : 5, value_changed);
  printf("checker methods at 1-ply: FULL equals FOLD under three owners; LEAF equals FULL on the opponent's cube, differs on %d centered decisions\n", leaf_changed);
  CHECK(tree_bad == 0, "checker methods: %d decisions break the root method's tree", tree_bad);
  CHECK(value_changed > 0, "checker methods change no value");
  CHECK(full_bad == 0, "checker FULL vs FOLD at 1-ply: %d decisions differ", full_bad);
  CHECK(leaf_bad == 0, "checker LEAF vs FULL at 1-ply on the opponent's cube: %d decisions differ", leaf_bad);
  CHECK(leaf_changed > 0, "checker LEAF equals FULL on every centered decision");
  bgdb_set_bearoff_ts(e, 1);
}

// At 1-ply HORIZON's value of a play is minus the opponent's no-double
// value of it under the cube's horizon method, on the mirrored position:
// in money per cube unit, at 5-away 7-away in match-winning chances.
// The mirrored search flips the probabilities twice, so a few ulps apart.
static void test_checker_horizon_identity (bgdb_engine* e, const std::vector<json>& rows, bgdb_checker_result* a) {
  bgdb_set_bearoff_ts(e, 0);
  std::vector<const json*> contact = contact_rows(rows, 20);
  const CubeContext contexts[] = {CHECKER_CONTEXTS[0], CHECKER_CONTEXTS[3]};
  double worst = 0.0;
  int plays = 0, failed = 0;
  for (const json* row : contact) {
    int d1, d2;
    fixed_roll(*row, &d1, &d2);
    for (const CubeContext& c : contexts) {
      bgdb_pos p = cube_pos(*row, c);
      if (eval_checker_with(e, BGDB_CHECKER_HORIZON, p, d1, d2, 1, a) != 0) { failed++; continue; }
      for (int k = 0; k < a->nplays; k++) {
        if (a->plays[k].eval_ply != 1) continue;
        bgdb_pos m = mirror_successor(a->plays[k], p);
        bgdb_cube_result r;
        if (eval_cube_with(e, BGDB_CUBE_HORIZON, m, 1, &r) != 0) { failed++; continue; }
        double d;
        if (c.me_away) {
          float mover = emg_to_mwc(a->plays[k].cubeful_equity, p.me_away, p.opp_away, p.cube_value);
          float opp = emg_to_mwc(r.no_double, m.me_away, m.opp_away, m.cube_value);
          d = std::fabs((double)mover - (1.0 - (double)opp));
        } else {
          d = std::fabs((double)a->plays[k].cubeful_equity + (double)r.no_double);
        }
        worst = std::max(worst, d);
        plays++;
      }
    }
  }
  printf("checker HORIZON at 1-ply against the mirrored cube horizon: %d plays, max |diff| %.2e\n", plays, worst);
  CHECK(failed == 0, "checker horizon identity: %d evaluations failed", failed);
  CHECK(worst <= 1e-6, "checker horizon identity: max |diff| %.2e above 1e-6", worst);
  bgdb_set_bearoff_ts(e, 1);
}

// The opponent's fold, the dead cube and the setter. The fold position is
// test_full_forced_doubles' bear-off with the sides swapped: the mover has
// six checkers on the 1-point and rolls 21, and the opponent, on roll at
// the play, bears off both checkers with 34 rolls of 36. Both sides have
// borne off checkers, so neither has a gammon, and the opponent's best is
// double/pass: FOLD gives -1, and HORIZON the no-double value, above -1.
// With the mover owning the cube the opponent cannot double, and the two
// agree.
static void test_checker_fold (bgdb_engine* e, const std::vector<json>& rows, bool longer, bgdb_checker_result* a, bgdb_checker_result* b) {
  bgdb_set_bearoff_ts(e, 0);
  bgdb_pos p;
  memset(&p, 0, sizeof(p));
  p.me[1] = 6;
  p.opp[22] = 1;
  p.opp[24] = 1;
  p.cube_value = 1;
  p.cube_efficiency = 0.76f;
  int rh = eval_checker_with(e, BGDB_CHECKER_HORIZON, p, 2, 1, 1, a);
  int rf = eval_checker_with(e, BGDB_CHECKER_FOLD, p, 2, 1, 1, b);
  printf("checker fold at 1-ply: HORIZON %.7f, FOLD %.7f (the opponent's double/pass is -1)\n", a->plays[0].cubeful_equity, b->plays[0].cubeful_equity);
  CHECK(rh == 0 && rf == 0 && a->nplays == 1 && b->nplays == 1, "checker fold: evaluation failed");
  CHECK(b->plays[0].cubeful_equity == -1.0f, "checker fold: FOLD %.7f, expected -1", b->plays[0].cubeful_equity);
  CHECK(a->plays[0].cubeful_equity > -1.0f, "checker fold: HORIZON %.7f, expected above -1", a->plays[0].cubeful_equity);
  bgdb_cube_result r;
  CHECK(eval_cube_with(e, BGDB_CUBE_HORIZON, mirror_successor(a->plays[0], p), 1, &r) == 0 &&
        std::fabs(a->plays[0].cubeful_equity + r.no_double) <= 1e-6f, "checker fold: HORIZON %.7f is not -ND %.7f", a->plays[0].cubeful_equity, -r.no_double);
  p.cube_value = 2;
  p.cube_owner = 1;
  rh = eval_checker_with(e, BGDB_CHECKER_HORIZON, p, 2, 1, 1, a);
  rf = eval_checker_with(e, BGDB_CHECKER_FOLD, p, 2, 1, 1, b);
  CHECK(rh == 0 && rf == 0 && same_checker(a, b), "checker fold: with the mover's cube, FOLD differs from HORIZON");

  // The dead cube: in the Crawford game every method is the root method.
  std::vector<const json*> contact = contact_rows(rows, 20);
  int dead_bad = 0, dead = 0;
  for (int ply = 1; ply <= 2; ply++) {
    const int count = ply == 2 && !longer ? 5 : (int)contact.size();
    for (int ci = 0; ci < count; ci++) {
      const json* row = contact[(size_t)ci * contact.size() / (size_t)count];
      int d1, d2;
      fixed_roll(*row, &d1, &d2);
      bgdb_pos q = cube_pos(*row, CHECKER_CONTEXTS[0]);
      q.jacoby = 0;
      q.me_away = 1;
      q.opp_away = 3;
      q.crawford = 1;
      eval_checker_with(e, BGDB_CHECKER_ROOT, q, d1, d2, ply, a);
      for (int method = BGDB_CHECKER_HORIZON; method <= BGDB_CHECKER_LEAF; method++) {
        if (eval_checker_with(e, method, q, d1, d2, ply, b) != 0 || !same_checker(a, b)) dead_bad++;
        dead++;
      }
    }
  }
  printf("checker methods in the Crawford game: %d decisions equal the root method bit for bit\n", dead);
  CHECK(dead_bad == 0, "checker methods in the Crawford game: %d decisions differ from the root method", dead_bad);

  CHECK(bgdb_set_checker_method(e, -1) == -1 && bgdb_set_checker_method(e, 5) == -1, "the checker setter accepts -1 or 5");
  p = opening();
  CHECK(eval_checker_with(e, BGDB_CHECKER_FULL, p, 3, 1, BGDB_FULL_MAX_PLY + 1, a) == -1, "checker FULL above ply %d accepted", BGDB_FULL_MAX_PLY);
  CHECK(eval_checker_with(e, BGDB_CHECKER_LEAF, p, 3, 1, BGDB_FULL_MAX_PLY, a) == -1, "checker LEAF above ply %d accepted", BGDB_FULL_MAX_PLY - 1);
  bgdb_set_bearoff_ts(e, 1);
}

// ── The corrected match take point ──────────────────────────────────

// The take point fix touches only match play, so money play must stay
// HedgeHog's: at 0-ply, under the three money contexts, the root method's
// three equities equal cube_evaluate_double_jacoby on bgdb_eval_0ply's
// probabilities, bit for bit. The root method used that function until the
// cube adoption plan replaced it with search_cube.hpp's leaf values.
static void test_money_matches_hedgehog (bgdb_engine* e, const std::vector<json>& rows) {
  // The search's cube methods are compared here, so the two-sided table,
  // which would answer a short bear-off for every method, is off.
  bgdb_set_bearoff_ts(e, 0);
  const char* money[] = {"money-jacoby", "money-no-jacoby", "money-owned-2"};
  int bad = 0, decisions = 0;
  for (int i = 0; i < 50; i++) {
    const json& row = spread_row(rows, i, 50);
    for (const char* name : money) {
      const CubeContext& c = cube_context(name);
      bgdb_pos p = cube_pos(row, c);
      float probs[5];
      bgdb_eval_0ply(e, &p, probs);
      EvalResult r = eval_result_from_output(probs);
      CubeState cube = {(uint8_t)c.cube_value, c.cube_owner ? CUBE_OWNED_BY_BLACK : CUBE_CENTERED};
      CubeDecision d = cube_evaluate_double_jacoby(&r, p.cube_efficiency, &cube, BG_BLACK, c.jacoby);
      bgdb_cube_result k;
      int rc = eval_cube_with(e, BGDB_CUBE_ROOT, p, 0, &k);
      decisions++;
      bool ok = rc == 0 && same_bits(k.no_double, d.no_double_equity) && same_bits(k.double_take, d.double_take_equity) &&
                same_bits(k.double_pass, d.double_pass_equity);
      if (!ok) {
        if (bad < 5) fprintf(stderr, "  row %d %s: root method %.9g / %.9g / %.9g, HedgeHog %.9g / %.9g / %.9g\n", (int)row["id"], name,
                             k.no_double, k.double_take, k.double_pass, d.no_double_equity, d.double_take_equity, d.double_pass_equity);
        bad++;
      }
    }
  }
  printf("money at 0-ply = HedgeHog's cube_evaluate_double_jacoby: %d decisions, %d differ\n", decisions, bad);
  CHECK(bad == 0, "money at 0-ply: %d decisions differ from HedgeHog's cube_evaluate_double_jacoby", bad);
  set_default_levers(e);
  bgdb_set_bearoff_ts(e, 1);
}

// HedgeHog's live take point (cube_decision.c match_live_tp, static there),
// rebuilt from the copied dead take point: TP_dead(c) × (1 − TP_opp(2c)).
static float hedgehog_live_tp (const EvalResult* e, int my_away, int opp_away, int cv, int pc) {
  int doubled = cv * 2;
  float tp_dead = bgdb::mc_dead_tp(e, my_away, opp_away, cv, pc);
  if (doubled > my_away * 4 || doubled > opp_away * 4 || cv >= 64) return tp_dead;
  EvalResult opp = eval_flip(e);
  float result = tp_dead * (1.0f - hedgehog_live_tp(&opp, opp_away, my_away, doubled, pc));
  return result < 0.0f ? 0.0f : result > 1.0f ? 1.0f : result;
}

// A five-output result with the given win and conditional gammon rates.
static EvalResult result_with (float win, float gammon_win_rate, float gammon_loss_rate) {
  EvalResult r;
  memset(&r, 0, sizeof(r));
  r.win = win;
  r.gammon_win = win * gammon_win_rate;
  r.gammon_loss = (1.0f - win) * gammon_loss_rate;
  r.output_mode = NN_OUTPUT_MODE_NESTED;
  return r;
}

// With no gammon wins for the taker the two take points are the same
// formula, so the corrected function must equal HedgeHog's. At a long
// score (25-away 25-away) the match is close to money, so the corrected
// live take point must be near Janowski's money take point
// (L - 0.5) / (W + L + 0.5), and nearer than HedgeHog's.
static void test_match_tp_formula () {
  const int scores[3][2] = {{5, 7}, {2, 4}, {3, 1}};
  const CubeOwnership owns[3] = {EQUITY_CENTERED_CUBE, EQUITY_WE_OWN_CUBE, EQUITY_OPPONENT_OWNS};
  int bad = 0, checked = 0;
  for (const auto& sc : scores) {
    CubeMatchScore score = cube_score_from_aways(sc[0], sc[1]);
    for (float win = 0.05f; win < 1.0f; win += 0.1f) {
      EvalResult r = result_with(win, 0.0f, 0.0f);
      for (CubeOwnership o : owns) {
        for (int cv : {1, 2}) {
          float a = match_cubeful_mwc(&r, 0.76f, &score, cv, o);
          float b = bgdb::match_cubeful_mwc_fixed(&r, 0.76f, &score, cv, o);
          checked++;
          if (std::fabs(a - b) > 1e-7f) bad++;
        }
      }
    }
  }
  printf("match take point, no gammons: %d values equal to HedgeHog's\n", checked - bad);
  CHECK(bad == 0, "match take point, no gammons: %d values differ from HedgeHog's", bad);

  // The take point of the side doubled (`r` is that side's view) at a long
  // score, against Janowski's money take point.
  double worst_fixed = 0.0, worst_hh = 0.0;
  for (float win = 0.15f; win <= 0.351f; win += 0.05f) {
    for (float gw : {0.1f, 0.25f, 0.4f}) {
      EvalResult r = result_with(win, gw, gw);
      double W = cubeful_avg_win_value(&r), L = cubeful_avg_loss_value(&r);
      double janowski = (L - 0.5) / (W + L + 0.5);
      worst_fixed = std::max(worst_fixed, std::fabs(bgdb::mc_live_tp(&r, 25, 25, 1, 0) - janowski));
      worst_hh = std::max(worst_hh, std::fabs(hedgehog_live_tp(&r, 25, 25, 1, 0) - janowski));
    }
  }
  printf("match take point at 25-away 25-away, against Janowski's money take point: corrected within %.4f, HedgeHog's within %.4f\n",
         worst_fixed, worst_hh);
  CHECK(worst_fixed <= 0.01, "match take point at 25-away 25-away: %.4f from Janowski's money take point", worst_fixed);
  CHECK(worst_fixed < worst_hh, "the corrected take point is not nearer Janowski's than HedgeHog's");

  // The checker path's EMG form (completeness plan Task 2). With no gammon
  // wins it equals HedgeHog's match_cubeful_emg_jacoby, because the MWC is
  // the same. At 25-away 25-away, the centered cube's cubeful equity is
  // near the money value, and nearer than HedgeHog's.
  bad = 0;
  checked = 0;
  for (const auto& sc : scores) {
    CubeMatchScore score = cube_score_from_aways(sc[0], sc[1]);
    for (float win = 0.05f; win < 1.0f; win += 0.1f) {
      EvalResult r = result_with(win, 0.0f, 0.0f);
      for (CubeOwnership o : owns) {
        for (int cv : {1, 2}) {
          float a = match_cubeful_emg_jacoby(&r, 0.76f, &score, cv, o, 0);
          float b = bgdb::match_cubeful_emg_fixed(&r, 0.76f, &score, cv, o, 0);
          checked++;
          if (std::fabs(a - b) > 1e-6f) bad++;
        }
      }
    }
  }
  CHECK(bad == 0, "match EMG, no gammons: %d values differ from HedgeHog's", bad);
  CubeMatchScore long_score = cube_score_from_aways(25, 25);
  double emg_fixed = 0.0, emg_hh = 0.0;
  for (float win = 0.15f; win <= 0.851f; win += 0.05f) {
    for (float gw : {0.1f, 0.25f, 0.4f}) {
      EvalResult r = result_with(win, gw, gw);
      double money = cubeful_equity_by_ownership(&r, 0.76f, EQUITY_CENTERED_CUBE);
      emg_fixed = std::max(emg_fixed, std::fabs(bgdb::match_cubeful_emg_fixed(&r, 0.76f, &long_score, 1, EQUITY_CENTERED_CUBE, 0) - money));
      emg_hh = std::max(emg_hh, std::fabs(match_cubeful_emg_jacoby(&r, 0.76f, &long_score, 1, EQUITY_CENTERED_CUBE, 0) - money));
    }
  }
  printf("match EMG: %d values equal to HedgeHog's with no gammons; at 25-away 25-away against money, corrected within %.4f, HedgeHog's within %.4f\n",
         checked - bad, emg_fixed, emg_hh);
  CHECK(emg_fixed < emg_hh, "the corrected EMG is not nearer the money value than HedgeHog's at 25-away 25-away");
}

// The two-sided bearoff table (completeness plan Task 5): the switch, hand-
// worked values through the engine's own calls, and no change outside the
// table's class. The last checker on the 6-point against the opponent's last
// on their 1-point: 27 of 36 rolls bear off, so money no double is 0.5 and
// double/take 1.0; at 3-away 3-away no double is 0.75 MET(2,3) + 0.25
// MET(3,2).
static void test_bearoff_ts (bgdb_engine* e, const std::vector<json>& rows, bgdb_checker_result* a, bgdb_checker_result* b) {
  CHECK(bgdb_set_bearoff_ts(e, 2) == -1 && bgdb_set_bearoff_ts(e, -1) == -1, "bearoff_ts took a value other than 0 or 1");
  bgdb_pos p;
  memset(&p, 0, sizeof(p));
  p.me[6] = 1;
  p.opp[24] = 1;
  p.cube_value = 1;
  p.cube_efficiency = 0.76f;
  bgdb_cube_result c;

  bgdb_set_bearoff_ts(e, 0);
  CHECK(bgdb_eval_cube(e, &p, 2, 0, &c) == 0 && c.leaf_calls > 0, "bearoff_ts off: the cube was not searched");
  bgdb_set_bearoff_ts(e, 1);
  CHECK(bgdb_eval_cube(e, &p, 2, 0, &c) == 0, "bearoff_ts money cube failed");
  CHECK(c.leaf_calls == 0, "bearoff_ts money cube searched (%llu leaves)", (unsigned long long)c.leaf_calls);
  CHECK(std::fabs(c.no_double - 0.5f) < 1e-4f && std::fabs(c.double_take - 1.0f) < 1e-4f && c.double_pass == 1.0f,
        "bearoff_ts money cube: %.6f %.6f %.6f, expected 0.5 1 1", c.no_double, c.double_take, c.double_pass);

  p.me_away = 3;
  p.opp_away = 3;
  CHECK(bgdb_eval_cube(e, &p, 2, 0, &c) == 0 && c.leaf_calls == 0, "bearoff_ts match cube failed or searched");
  CubeMatchScore score = cube_score_from_aways(3, 3);
  float lo, hi;
  match_emg_anchors(&score, 1, &lo, &hi);
  const float nd = mwc_to_equity(0.75f * met_get(2, 3) + 0.25f * met_get(3, 2), lo, hi);
  CHECK(std::fabs(c.no_double - nd) < 1e-4f, "bearoff_ts match no double %.6f, expected %.6f", c.no_double, nd);

  // Two checkers home, 6-1 to roll: bearing both off is the best play, +1.
  memset(&p, 0, sizeof(p));
  p.me[6] = 1;
  p.me[1] = 1;
  p.opp[24] = 1;
  p.cube_value = 1;
  p.cube_efficiency = 0.76f;
  CHECK(bgdb_eval_checker(e, &p, 6, 1, 2, 0, a) == 0 && a->leaf_calls == 0, "bearoff_ts checker failed or searched");
  CHECK(std::fabs(a->plays[0].cubeful_equity - 1.0f) < 1e-6f && a->plays[0].probs[0] == 1.0f,
        "bearoff_ts checker: top play %.6f, expected the win at 1", a->plays[0].cubeful_equity);

  // Outside the class the table changes nothing.
  int checked = 0, differ = 0;
  for (int i = 0; i < 20; i++) {
    bgdb_pos q = pos_from_row(spread_row(rows, i, 20));
    bgdb_cube_result c0, c1;
    bgdb_set_bearoff_ts(e, 0);
    bgdb_eval_checker(e, &q, 5, 3, 1, 0, a);
    int r0 = bgdb_eval_cube(e, &q, 1, 0, &c0);
    bgdb_set_bearoff_ts(e, 1);
    bgdb_eval_checker(e, &q, 5, 3, 1, 0, b);
    int r1 = bgdb_eval_cube(e, &q, 1, 0, &c1);
    if (b->leaf_calls == 0 && a->leaf_calls > 0) continue;   // the table answered: in the class, not this check
    checked++;
    bool same = a->nplays == b->nplays && r0 == r1 && (r0 != 0 || same_cube(c0, c1));
    for (int k = 0; same && k < a->nplays; k++) same = same_play(a->plays[k], b->plays[k]);
    if (!same) differ++;
  }
  set_default_levers(e);
  bgdb_set_bearoff_ts(e, 0);
  printf("bearoff_ts: hand values hold (money and 3-away 3-away cube, a winning bear-off play); %d of %d positions outside the class unchanged\n",
         checked - differ, checked);
  CHECK(differ == 0, "bearoff_ts changed %d positions outside its class", differ);
}

static void test_bearoff (bgdb_engine* e, const std::vector<uint8_t>& table_f32, const std::vector<uint8_t>& table_u16,
                          const std::vector<json>& rows) {
  struct Case { const std::vector<uint8_t>* table; const char* name; double tol; };
  json bound = rows.empty() ? json() : rows[0]["uint16Bound"];
  double u16_tol = bound.is_number() ? (double)bound : 1e-4;
  Case cases[2] = {{&table_f32, "float32", 1e-6}, {&table_u16, "uint16", u16_tol}};
  for (const Case& c : cases) {
    CHECK(bgdb_set_bearoff(e, c.table->data(), c.table->size()) == 0, "set_bearoff %s", c.name);
    double worst = 0.0;
    for (size_t i = 1; i < rows.size(); i++) {
      bgdb_pos p = pos_from_row(rows[i]);
      float probs[5];
      bgdb_eval_0ply(e, &p, probs);
      for (int k = 0; k < 5; k++) {
        double d = std::fabs((double)probs[k] - (double)rows[i]["probs"][k]);
        if (d > worst) worst = d;
      }
    }
    printf("bearoff parity (%s): %zu positions, max |diff| %.3g (tolerance %.3g)\n", c.name, rows.size() - 1, worst, c.tol);
    CHECK(worst <= c.tol, "bearoff parity %s: %.3g > %.3g", c.name, worst, c.tol);
  }

  // Both sides on their last checker: win = the on-roll side's chance to clear
  // in one roll. From the 2-point every roll clears; from the 4-point every
  // roll but 2-1 does (34/36). Float32 table.
  bgdb_set_bearoff(e, table_f32.data(), table_f32.size());
  bgdb_pos p;
  memset(&p, 0, sizeof(p));
  p.me[2] = 1;
  p.opp[22] = 1;
  p.cube_value = 1;
  float probs[5];
  bgdb_eval_0ply(e, &p, probs);
  CHECK(probs[0] == 1.0f, "last checker on the 2-point: win %.6f, expected 1", probs[0]);
  p.me[2] = 0;
  p.me[4] = 1;
  bgdb_eval_0ply(e, &p, probs);
  CHECK(std::fabs(probs[0] - 34.0f / 36.0f) < 1e-6f, "last checker on the 4-point: win %.6f, expected 34/36", probs[0]);
  bgdb_set_bearoff(e, nullptr, 0);
}

// A part past the root filter (local engine integration plan Task 7). The
// client searches a played play that the filter cut with one part call at
// its own rank. Three checks: only the rank asked for is searched; it gets
// the figures a part over every rank gives it; and that part's first
// BGDB_ROOT_FILTER ranks are bgdb_eval_checker's searched plays.
static void test_part_past_filter (bgdb_engine* e, const std::vector<json>& rows, bgdb_checker_result* a, bgdb_checker_result* b) {
  set_default_levers(e);
  bgdb_set_checker_method(e, BGDB_CHECKER_LEAF);
  int tested = 0;
  int bad = 0;
  for (size_t i = 0; i < rows.size() && tested < 12; i += 7) {
    bgdb_pos p = pos_from_row(rows[i]);
    int d1, d2;
    fixed_roll(rows[i], &d1, &d2);
    int ply = tested < 10 ? 1 : 2;
    if (bgdb_eval_checker_part(e, &p, d1, d2, ply, 0, 0, BGDB_MAX_PLAYS, a) != 0) continue;
    int n = a->nplays;
    if (n < BGDB_ROOT_FILTER + 4) continue;

    // The two-sided table answers every play from exact values, with no search.
    if (a->leaf_calls == 0) continue;
    tested++;

    int k = BGDB_ROOT_FILTER + 2;
    bgdb_eval_checker_part(e, &p, d1, d2, ply, 0, k, k + 1, b);
    for (int j = 0; j < n; j++) {
      if ((b->plays[j].eval_ply == ply) != (j == k)) {
        bad++;
        fprintf(stderr, "row %zu: rank %d searched %d, want %d\n", i, j, b->plays[j].eval_ply, j == k ? ply : 0);
        break;
      }
    }
    if (!same_play(a->plays[k], b->plays[k])) {
      bad++;
      fprintf(stderr, "row %zu: rank %d alone differs from the part over every rank\n", i, k);
    }

    bgdb_eval_checker(e, &p, d1, d2, ply, 0, b);
    for (int j = 0; j < BGDB_ROOT_FILTER; j++) {
      bool found = false;
      for (int m = 0; m < BGDB_ROOT_FILTER && !found; m++) found = same_play(a->plays[j], b->plays[m]);
      if (!found) {
        bad++;
        fprintf(stderr, "row %zu: rank %d differs from bgdb_eval_checker\n", i, j);
        break;
      }
    }
  }
  CHECK(tested >= 10, "part past the filter: only %d positions with %d plays or more", tested, BGDB_ROOT_FILTER + 4);
  CHECK(bad == 0, "part past the filter: %d mismatches", bad);
}

// --parity WEIGHTS REFERENCE: the tests that hold for any five-output
// network, on that network's weights and its own parity file.
static int parity_only (const char* weights_path, const char* rows_path) {
  std::vector<uint8_t> weights = read_file(weights_path);
  if (weights.empty()) { fprintf(stderr, "missing %s\n", weights_path); return 2; }
  std::vector<json> rows = read_jsonl(rows_path);
  if (rows.empty()) { fprintf(stderr, "missing %s\n", rows_path); return 2; }

  bgdb_engine* e = bgdb_open(weights.data(), weights.size());
  if (!e) { fprintf(stderr, "bgdb_open failed\n"); return 2; }

  test_parity(e, rows);
  test_simd_vs_scalar(e, rows);
  test_sparse_exact(e, rows);
  test_seat_symmetry(rows, weights);

  bgdb_close(e);
  printf(failures ? "%d FAILED\n" : "all passed\n", failures);
  return failures ? 1 : 0;
}

int main (int argc, char** argv) {
  bool longer = false;
  for (int i = 1; i < argc; i++) if (!std::strcmp(argv[i], "--long")) longer = true;

  for (int i = 1; i < argc; i++) {
    if (std::strcmp(argv[i], "--parity")) continue;
    if (i + 2 >= argc) { fprintf(stderr, "usage: test_native --parity WEIGHTS REFERENCE\n"); return 2; }
    return parity_only(argv[i + 1], argv[i + 2]);
  }

  std::vector<uint8_t> weights = read_file("build/puretd-prob5-512-512-256-256.bin");
  if (weights.empty()) { fprintf(stderr, "missing build/puretd-prob5-512-512-256-256.bin\n"); return 2; }
  std::vector<json> rows = read_jsonl("build/parity-reference.jsonl");
  if (rows.empty()) { fprintf(stderr, "missing build/parity-reference.jsonl\n"); return 2; }

  bgdb_engine* e = bgdb_open(weights.data(), weights.size());
  if (!e) { fprintf(stderr, "bgdb_open failed\n"); return 2; }
  bgdb_checker_result* a = (bgdb_checker_result*)malloc(sizeof(bgdb_checker_result));
  bgdb_checker_result* b = (bgdb_checker_result*)malloc(sizeof(bgdb_checker_result));
  for (int i = 1; i < argc; i++) {
    bool checker = !std::strcmp(argv[i], "--write-golden");
    bool cube = !std::strcmp(argv[i], "--write-golden-cube");
    if (checker || cube) {
      int rc = checker ? write_golden(e, rows, a) : write_golden_cube(e, rows);
      free(a);
      free(b);
      bgdb_close(e);
      return rc;
    }
  }

  test_parity(e, rows);
  test_simd_vs_scalar(e, rows);
  test_outcome_rules();
  test_sparse_exact(e, rows);
  test_seat_symmetry(rows, weights);
  test_move_generation(rows);
  test_opening_31(e, a);
  test_reduced_equals_full_at_ply1(e, rows, a, b);
  test_dmp(e, rows, a);

  std::vector<uint8_t> t32 = read_file("build/bearoff-os6.bin");
  std::vector<uint8_t> t16 = read_file("build/bearoff-os6-u16.bin");
  std::vector<json> brows = read_jsonl("build/bearoff-parity.jsonl");
  if (!t32.empty() && !t16.empty() && !brows.empty()) test_bearoff(e, t32, t16, brows);
  else printf("bearoff: skipped (table not built)\n");

  test_batch_exact(e, rows, t32, longer, a, b);
  test_golden(e, rows, longer, a, GOLDEN, BGDB_CHECKER_LEAF);
  test_golden(e, rows, longer, a, GOLDEN_PRE_FOLD, BGDB_CHECKER_ROOT);
  test_cube_option(e, rows);
  test_golden_cube(e, rows, longer);
  test_horizon_identities(e, rows, longer);
  test_horizon_per_roll_mean(e, rows, weights);
  test_horizon_certain_win(e);
  test_full_identities(e, rows, longer);
  test_full_forced_doubles(e);
  test_leaf_decision(e, rows);
  test_full_opponent_may_double();
  test_checker_methods(e, rows, longer, a, b);
  test_checker_horizon_identity(e, rows, a);
  test_checker_fold(e, rows, longer, a, b);
  test_money_matches_hedgehog(e, rows);
  test_match_tp_formula();
  test_bearoff_ts(e, rows, a, b);
  test_part_past_filter(e, rows, a, b);

  free(a);
  free(b);
  bgdb_close(e);
  printf(failures ? "%d FAILED\n" : "all passed\n", failures);
  return failures ? 1 : 0;
}
