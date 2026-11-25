/*
 * bgdb_engine.h - The local engine's C ABI.
 *
 * One engine = the PureTD five-output net (and optionally the one-sided
 * bearoff table) inside HedgeHog's MIT search. The same ABI serves the native
 * CLI, the native tests and the WASM build.
 *
 * Positions arrive decoded, in the on-roll player's numbering (the wire's
 * spelling in docs/engine-api.md): points 1..24 with 1 nearest the on-roll
 * player's off, 25 = bar, 0 = off. The JS side decodes XGIDs; there is no
 * second XGID parser here.
 *
 * Plies are counted gnubg's way: 0-ply is the bare net. A checker play at
 * ply n is its successor searched to depth n with the opponent to roll; a
 * cube decision at ply n is the position searched to depth n with the doubler
 * to roll. full_width = 0 selects gnubg's reduced search (search_reduced.hpp);
 * at ply <= 1 the two are the same.
 *
 * Equities follow worker.py: cubelessEquity is the money formula on the five
 * probabilities at any score; cubefulEquity is normalized (EMG at a match
 * score, per cube unit for money), from the on-roll player's view. Cube
 * equities are the doubler's, normalized to the cube before the double, so a
 * double/pass is +1.
 *
 * Not thread-safe: an engine holds scratch buffers. One engine per thread.
 */

#ifndef BGDB_ENGINE_H
#define BGDB_ENGINE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The root filter: a checker evaluation at ply >= 1 scores every legal play
 * at 0-ply and searches only the first BGDB_ROOT_FILTER plays of that
 * prescan, with no equity threshold. This is the movefilter worker.py
 * installs for gnubg (accept 8 at level 0, intermediate cuts off). */
#define BGDB_ROOT_FILTER 8

#define BGDB_MAX_PLAYS 4096
#define BGDB_VERDICT_LEN 16

typedef struct bgdb_engine bgdb_engine;

typedef struct {
  uint8_t me[25];        /* [p], p = 1..24: on-roll checkers on point p; [0] unused */
  uint8_t opp[25];       /* [p]: opponent checkers on the on-roll player's point p */
  uint8_t me_bar, opp_bar;
  uint8_t me_off, opp_off;   /* informational; derived counts are used */
  int cube_value;        /* 1, 2, 4, ... */
  int cube_owner;        /* 0 centered, 1 on-roll player, -1 opponent */
  int me_away, opp_away; /* points each needs; both 0 for money */
  int crawford;          /* 1 in the Crawford game */
  int jacoby;            /* money only */
  float cube_efficiency; /* Janowski x; 0 means the HedgeHog default 0.68 */
} bgdb_pos;

typedef struct {
  int nmoves;
  int8_t moves[4][2];    /* [from, to] in on-roll numbering, 25 = bar, 0 = off */
  char successor[27];    /* 26-char XGID position string after the play, on-roll player as bottom */
  float probs[5];        /* win, winGammon, winBackgammon, loseGammon, loseBackgammon */
  float cubeless_equity;
  float cubeful_equity;
  int eval_ply;          /* the ply this play was searched at: 0 outside the root filter */
} bgdb_play;

typedef struct {
  int nplays;            /* 0: no legal play (a dance) */
  bgdb_play plays[BGDB_MAX_PLAYS];   /* ranked by cubeful equity, best first */
  uint64_t leaf_calls;   /* net forward passes this call made */
} bgdb_checker_result;

typedef struct {
  float probs[5];
  float no_double;
  float double_take;
  float double_pass;
  char verdict[BGDB_VERDICT_LEN];    /* no-double | double-take | double-pass | too-good */
  uint64_t leaf_calls;
} bgdb_cube_result;

/* Load the net from a BGNV buffer. NULL on failure. */
bgdb_engine* bgdb_open (const uint8_t* weights, size_t len);
void bgdb_close (bgdb_engine* e);
#ifdef BGDB_LEAF_FOX
/* The research build only (make native-fox; eval_fox.h): load HedgeHog's
 * .ogxf model at `path` as the leaf, in place of the PureTD net. Call it
 * once, after bgdb_open. Returns 0, or -1 when the model does not load. */
int bgdb_open_fox (bgdb_engine* e, const char* path);
/* The research build only: 1 turns on the open mode (eval_fox.h), where
 * checker and cube requests run HedgeHog's open search_community and cube
 * code with no Grebe table, and 0 turns it off. Returns 0, or -1. */
int bgdb_set_open (bgdb_engine* e, int on);
#endif

/* Attach (buffer) or detach (NULL) the one-sided bearoff table. 0 on success. */
int bgdb_set_bearoff (bgdb_engine* e, const uint8_t* table, size_t len);

/* The lever switch, for timing the speed levers against each other in one
 * build. simd: 1 the SIMD forward pass, 0 the scalar nn_eval.c pass (they
 * differ by rounding only). sparse: the SIMD pass skips zero inputs (exact).
 * batch: the search evaluates a node's leaf children in one call (exact).
 * tile: the SIMD pass's rows per micro-kernel, 1..4 (exact). cube: the cube
 * method of bgdb_eval_cube (BGDB_CUBE_*; it changes the cube equities by
 * design, and never checker play). bgdb_open sets simd 1, sparse 1, batch 1,
 * tile 4, cube BGDB_CUBE_FULL. Returns 0, or -1 on a value out of range or a
 * cube method this build does not implement; on -1 no lever changes. */
int bgdb_set_options (bgdb_engine* e, int simd, int sparse, int batch, int tile, int cube);

/* The two-sided bearoff table (src/bearoff_ts.hpp; Grebe completeness plan
 * Task 5): on (1, the default since 2026-11-11, agreed with the maintainer) or off (0,
 * for a comparison or a device short of memory). When on, a
 * checker or cube decision whose position is in the table's class (each side
 * at most six checkers, all home, nobody on the bar) is answered from exact
 * cubeful values instead of the search: every legal play gets its exact
 * value, and the cube its three exact equities, with leaf_calls 0. The money
 * table is built on the first such request (about 0.3 s in WASM, 6.5 MB), a
 * match score's tables on its first request at that score (2 to 4 s, 22 to
 * 36 MB; the last score is kept). Returns 0, or -1 on a value other than 0
 * or 1. */
int bgdb_set_bearoff_ts (bgdb_engine* e, int on);

/* The cube methods (cubeful search spec § 3.1, src/search_cube.hpp). ROOT:
 * search the five probabilities with the cube left out, apply Janowski's
 * formula once at the root. HORIZON (stage 1): Janowski's formula at every
 * leaf, the values averaged up the same tree. FULL (stage 2, the default):
 * the horizon, plus the cube decision of the player on roll at every chance
 * node below the root; bgdb_eval_cube returns -1 for it above ply 4. All
 * three keep the same move choices, probabilities and leaf count. Match play
 * uses the corrected live take point (src/match_cube.hpp) under all three.
 * The root method and the horizon stay as the full recursion's comparison
 * points: the horizon equals the root method at 0-ply, and the full
 * recursion equals the horizon up to 1-ply. LEAF: the full recursion plus
 * the cube decision of the player on roll at every leaf (Grebe completeness
 * plan Task 6b), under the same ply limit. */
#define BGDB_CUBE_ROOT 0
#define BGDB_CUBE_HORIZON 1
#define BGDB_CUBE_FULL 2
#define BGDB_CUBE_LEAF 3

/* The checker methods (Grebe cubeful checker search plan, Decision 3): how
 * a checker evaluation at ply >= 1 values each play the root filter
 * searches. The 0-ply prescan, its ranking, bgdb_best_play_0ply and every
 * 0-ply answer are the same under all five (Decision 2). Each method keeps
 * bgdb::search's tree: the five probabilities, cubelessEquity and leaf_calls
 * are the same bits under all five; only cubefulEquity, and so the ranking,
 * differs. A searched play is the opponent's position before the roll, and
 * the opponent is the doubler there.
 *   ROOT (0): Janowski's formula once, on the averaged probabilities, in
 *     the mover's view. The default until 2026-11-12; it stays for the
 *     identity tests and comparisons.
 *   HORIZON (1): the opponent's no-double value under the horizon
 *     (src/search_cube.hpp search_horizon), with no cube decision at the play.
 *   FOLD (2): the horizon, and the opponent's own cube decision at the play:
 *     F = max(ND, min(DT, DP)) where the opponent may double, else ND.
 *   FULL (3): as FOLD, with the full recursion's cube decisions below the
 *     play. At 1-ply it equals FOLD. bgdb_eval_checker returns -1 for it
 *     above ply 4.
 *   LEAF (4): as FULL, and at each leaf the cube decision of the player on
 *     roll there (the cube method BGDB_CUBE_LEAF's leaf decision): PureTD's
 *     leaf fold. bgdb_eval_checker returns -1 for it above ply 3. The
 *     default since 2026-11-12 (Grebe cubeful checker search plan Task 4,
 *     chosen by the maintainer): it beat ROOT at 1-ply and reduced 2-ply under XG and
 *     gnubg 3-ply, and on held-out sets, at no measurable cost.
 * The mover's value is -F in money (per cube unit) and 1 - F in match-winning
 * chances at a match score, as EMG on cubeful_value's anchors. In a Crawford
 * game the cube is dead, and every method gives the root method's value
 * (Decision 4a). Returns 0, or -1 on a value out of range. */
#define BGDB_CHECKER_ROOT 0
#define BGDB_CHECKER_HORIZON 1
#define BGDB_CHECKER_FOLD 2
#define BGDB_CHECKER_FULL 3
#define BGDB_CHECKER_LEAF 4

int bgdb_set_checker_method (bgdb_engine* e, int method);

/* Every legal play for dice d1, d2, ranked. 0 on success, < 0 on bad input,
 * or a ply above the checker method's limit. */
int bgdb_eval_checker (bgdb_engine* e, const bgdb_pos* p, int d1, int d2,
                       int ply, int full_width, bgdb_checker_result* out);

/* As bgdb_eval_checker, but searches at `ply` only the plays ranked
 * rank_lo .. rank_hi - 1 in the 0-ply prescan. A rank past the root filter
 * is searched too, so a caller can search one play the filter cut; a rank
 * past nplays is not. Every play comes back in prescan
 * order, not re-ranked: the unsearched plays keep their 0-ply figures and
 * eval_ply 0. Parts over disjoint rank ranges, each in its own engine,
 * merge into one bgdb_eval_checker result (js/rootSplit.mjs mergeParts);
 * each part's leaf_calls includes its own prescan. */
int bgdb_eval_checker_part (bgdb_engine* e, const bgdb_pos* p, int d1, int d2,
                            int ply, int full_width, int rank_lo, int rank_hi,
                            bgdb_checker_result* out);

/* The doubler's cube decision, the on-roll player doubling, by the cube
 * method bgdb_set_options set. 0 on success; -3 when no double is available
 * (Crawford game, or the opponent owns the cube); -1 on bad input, or the
 * full recursion above ply 4. */
int bgdb_eval_cube (bgdb_engine* e, const bgdb_pos* p, int ply, int full_width,
                    bgdb_cube_result* out);

/* The luck primitive: the 0-ply best play for one roll. Returns its index in
 * out->plays (always 0) or -1 on a dance. Writes only out->plays[0]. */
int bgdb_best_play_0ply (bgdb_engine* e, const bgdb_pos* p, int d1, int d2,
                         bgdb_checker_result* out);

/* Five probabilities of the position, on-roll player to roll, at 0-ply. For
 * parity tests. */
void bgdb_eval_0ply (bgdb_engine* e, const bgdb_pos* p, float probs[5]);

#ifdef __cplusplus
}
#endif

#endif
