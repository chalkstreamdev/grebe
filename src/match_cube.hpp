// match_cube.hpp
//
// Cubeful match-winning chances with a corrected live take point: a copy of
// HedgeHog's match_cubeful_mwc (vendor/hedgehog/src/cube/cube_decision.c,
// MIT, Eran Lambooij; LICENSES/hedgehog-MIT.txt) in which only the live take
// point differs. The vendored file is never edited, so the copy lives here.
// Its static helpers are copied with it, unchanged.
//
// The defect. HedgeHog's match_live_tp computes the taker's live take point
// at cube c as
//     TP_dead(c) × (1 − TP_opp(2c)),   TP_dead = (MWC(−c) − B) / (A − B),
// where A and B are the taker's gammon-weighted win and loss values at 2c.
// The taker's live curve after a take runs from (0, B) to their cash point
// (CP, MWC(+2c)), CP = 1 − TP_opp(2c). Its root at the pass value MWC(−c) is
//     (MWC(−c) − B) / (MWC(+2c) − B) × (1 − TP_opp(2c)).
// The two agree only when the taker has no gammon wins (then A = MWC(+2c)).
// In money units the correct form is Janowski's live take point
// (L − 0.5) / (W + L + 0.5); HedgeHog's is (L − 0.5) / (W + L) × (L + 1) /
// (W + L + 0.5). Money play uses Janowski's closed form directly, so only
// match play is affected.
//
// Measured 2026-11-08 (docs/research/2026-11-08-local-engine-cube-
// improvements.md § 2): with this take point, the root-method formula on gnubg
// 0-ply's own probabilities reproduces gnubg 0-ply's cube equities on every
// contact match-other row of the library, at x 0.76 exactly. HedgeHog's take
// point makes the formula double in 35 of 303 close decisions where gnubg
// 0-ply does not.
//
// The engine's only match cube formula: search_cube.hpp uses it under every
// cube method (docs/plans/completed/2026-11-09-local-engine-cube-adoption.md).
//
// Checker play has two formula sites, and both use this take point since
// 2026-11-11 (Grebe completeness plan Task 2, agreed with the maintainer):
//   - the root ranks plays with bgdb_engine.cpp cubeful_value, which calls
//     match_cubeful_emg_fixed below, HedgeHog's match_cubeful_emg_jacoby on
//     match_cubeful_mwc_fixed;
//   - the reduced search's inner nodes pick each roll's move with
//     search_reduced.hpp cubeful_equity_for_stm, which calls
//     match_cubeful_emg_inner below. It replaces HedgeHog's
//     cubeful_equity_match, a linear Janowski-on-EMG overlay 0.110 EMG from
//     MET-exact MWC on average (eval/equity.h). It changes move choice in
//     the checker search and in both cube searches, never a cube value.
// Measured against XG and gnubg 3-ply: the match cube improves under both
// judges (Δ −0.000041 per close decision over 12,905), and match checker
// play is unchanged or slightly better. Smart in match play takes 6 to 11%
// more time for the exact formula at the inner nodes.

#ifndef BGDB_MATCH_CUBE_HPP
#define BGDB_MATCH_CUBE_HPP

#include "cube/cube_decision.h"
#include "eval/equity.h"

namespace bgdb {

// cube_decision.c extract_gammon_rates, unchanged.
static inline void mc_gammon_rates (const EvalResult* e, float* g_w, float* bg_w, float* g_l, float* bg_l) {
  EvalResult s = cubeful_sanitize_outputs(e);
  float p = s.win;
  float q = 1.0f - p;
  *g_w = 0.0f; *bg_w = 0.0f; *g_l = 0.0f; *bg_l = 0.0f;
  if (p > 0.001f) {
    *g_w = s.gammon_win / p;
    *bg_w = s.bg_win / p;
  }
  if (q > 0.001f) {
    *g_l = s.gammon_loss / q;
    *bg_l = s.bg_loss / q;
  }
}

// cube_decision.c match_dead_tp_for_cv, unchanged: the dead-cube take point.
static inline float mc_dead_tp (const EvalResult* e, int my_away, int opp_away, int cv, int pc) {
  float mwc_pass = met_after_points_ex(my_away, opp_away, -cv, pc);
  int new_cv = cv * 2;
  float g_w, bg_w, g_l, bg_l;
  mc_gammon_rates(e, &g_w, &bg_w, &g_l, &bg_l);
  float A = (1.0f - g_w) * met_after_points_ex(my_away, opp_away, new_cv, pc)
          + (g_w - bg_w) * met_after_points_ex(my_away, opp_away, new_cv * 2, pc)
          + bg_w * met_after_points_ex(my_away, opp_away, new_cv * 3, pc);
  float B = (1.0f - g_l) * met_after_points_ex(my_away, opp_away, -new_cv, pc)
          + (g_l - bg_l) * met_after_points_ex(my_away, opp_away, -new_cv * 2, pc)
          + bg_l * met_after_points_ex(my_away, opp_away, -new_cv * 3, pc);
  float denom = A - B;
  if (denom < 0.001f) return 0.5f;
  float tp = (mwc_pass - B) / denom;
  if (tp < 0.0f) tp = 0.0f;
  if (tp > 1.0f) tp = 1.0f;
  return tp;
}

// The live take point, corrected: the root of the taker's live curve after
// the take, (0, B) to (CP, MWC(+2c)), at the pass value MWC(−c). The base
// case and the recursion on the opponent are HedgeHog's.
static inline float mc_live_tp (const EvalResult* e, int my_away, int opp_away, int cv, int pc) {
  int doubled = cv * 2;
  if (doubled > my_away * 4 || doubled > opp_away * 4 || cv >= 64) {
    return mc_dead_tp(e, my_away, opp_away, cv, pc);
  }
  float mwc_pass = met_after_points_ex(my_away, opp_away, -cv, pc);
  float g_w, bg_w, g_l, bg_l;
  mc_gammon_rates(e, &g_w, &bg_w, &g_l, &bg_l);
  float B = (1.0f - g_l) * met_after_points_ex(my_away, opp_away, -doubled, pc)
          + (g_l - bg_l) * met_after_points_ex(my_away, opp_away, -doubled * 2, pc)
          + bg_l * met_after_points_ex(my_away, opp_away, -doubled * 3, pc);
  float cash = met_after_points_ex(my_away, opp_away, doubled, pc);
  EvalResult opp = eval_flip(e);
  float cp = 1.0f - mc_live_tp(&opp, opp_away, my_away, doubled, pc);
  float denom = cash - B;
  if (denom < 0.001f) return 0.5f;
  float tp = (mwc_pass - B) / denom * cp;
  if (tp < 0.0f) tp = 0.0f;
  if (tp > 1.0f) tp = 1.0f;
  return tp;
}

// cube_decision.c mwc_piecewise_linear, unchanged.
static inline float mc_piecewise_linear (float p, float tp, float cp, float mwc_0, float mwc_tp, float mwc_cp, float mwc_1) {
  int use_cash_point = (cp > tp + 0.001f);
  if (p <= tp) {
    if (tp < 0.001f) return mwc_0;
    return mwc_0 + p * (mwc_tp - mwc_0) / tp;
  } else if (use_cash_point && p >= cp) {
    float denom = 1.0f - cp;
    if (denom < 0.001f) return mwc_1;
    return mwc_cp + (p - cp) * (mwc_1 - mwc_cp) / denom;
  } else if (use_cash_point) {
    float denom = cp - tp;
    if (denom < 0.001f) return (mwc_tp + mwc_cp) * 0.5f;
    return mwc_tp + (p - tp) * (mwc_cp - mwc_tp) / denom;
  } else {
    float denom = 1.0f - tp;
    if (denom < 0.001f) return mwc_1;
    return mwc_tp + (p - tp) * (mwc_1 - mwc_tp) / denom;
  }
}

// cube_decision.c mwc_live_we_own, unchanged.
static inline float mc_live_we_own (float p, float cp, float mwc_0, float mwc_cp, float mwc_1) {
  if (p <= cp) {
    if (cp < 0.001f) return mwc_0;
    return mwc_0 + p * (mwc_cp - mwc_0) / cp;
  }
  float denom = 1.0f - cp;
  if (denom < 0.001f) return mwc_1;
  return mwc_cp + (p - cp) * (mwc_1 - mwc_cp) / denom;
}

// cube_decision.c match_cubeful_mwc with mc_live_tp in place of
// match_live_tp. Everything else is unchanged.
static inline float match_cubeful_mwc_fixed (const EvalResult* e, float cube_efficiency, const CubeMatchScore* score,
                                             int cv, CubeOwnership ownership) {
  int my_away, opp_away;
  met_calc_away(score->match_length, score->my_score, score->opp_score, &my_away, &opp_away);
  int pc = (score != NULL && score->post_crawford) ? 1 : 0;
  float p = cubeful_sanitize_outputs(e).win;

  CubeState temp_cube;
  temp_cube.value = (uint8_t)(cv > 255 ? 255 : cv);
  temp_cube.owner = CUBE_CENTERED;
  float mwc_dead = cube_position_to_mwc(e, score, &temp_cube);
  if (cube_should_skip_for_score(score, cv)) return mwc_dead;

  float g_w, bg_w, g_l, bg_l;
  mc_gammon_rates(e, &g_w, &bg_w, &g_l, &bg_l);
  float mwc_0 = (1.0f - g_l) * met_after_points_ex(my_away, opp_away, -cv, pc)
              + (g_l - bg_l) * met_after_points_ex(my_away, opp_away, -cv * 2, pc)
              + bg_l * met_after_points_ex(my_away, opp_away, -cv * 3, pc);
  float mwc_tp = met_after_points_ex(my_away, opp_away, -cv, pc);
  float mwc_cp = met_after_points_ex(my_away, opp_away, cv, pc);
  float mwc_1 = (1.0f - g_w) * met_after_points_ex(my_away, opp_away, cv, pc)
              + (g_w - bg_w) * met_after_points_ex(my_away, opp_away, cv * 2, pc)
              + bg_w * met_after_points_ex(my_away, opp_away, cv * 3, pc);

  float mwc_live;
  if (ownership == EQUITY_WE_OWN_CUBE) {
    EvalResult opp_eval = eval_flip(e);
    float cp = 1.0f - mc_live_tp(&opp_eval, opp_away, my_away, cv, pc);
    mwc_live = mc_live_we_own(p, cp, mwc_0, mwc_cp, mwc_1);
  } else if (ownership == EQUITY_OPPONENT_OWNS) {
    float tp = mc_live_tp(e, my_away, opp_away, cv, pc);
    mwc_live = mc_piecewise_linear(p, tp, -1.0f, mwc_0, mwc_tp, mwc_cp, mwc_1);
  } else {
    float tp = mc_live_tp(e, my_away, opp_away, cv, pc);
    EvalResult opp_eval = eval_flip(e);
    float cp = 1.0f - mc_live_tp(&opp_eval, opp_away, my_away, cv, pc);
    if (tp >= cp) return mwc_dead;
    mwc_live = mc_piecewise_linear(p, tp, cp, mwc_0, mwc_tp, mwc_cp, mwc_1);
  }
  return mwc_dead * (1.0f - cube_efficiency) + mwc_live * cube_efficiency;
}

// eval/equity.h match_cubeful_emg_jacoby with match_cubeful_mwc_fixed in
// place of match_cubeful_mwc: the on-roll side's cubeful equity in EMG, on
// the anchors match_emg_equity uses, so the cubeful and the cubeless figure
// share one scale. Money play is HedgeHog's, unchanged.
static inline float match_cubeful_emg_fixed (const EvalResult* e, float cube_efficiency, const CubeMatchScore* score,
                                             int cv, CubeOwnership ownership, int jacoby) {
  if (e->output_mode == NN_OUTPUT_MODE_SCALAR_EQUITY) return e->win;
  if (score == NULL || score->match_length <= 0) return cubeful_equity_by_ownership_jacoby(e, cube_efficiency, ownership, jacoby);
  if (cv < 1) cv = 1;
  if (cv > 255) cv = 255;
  float lo, hi;
  match_emg_anchors(score, cv, &lo, &hi);
  return mwc_to_equity(match_cubeful_mwc_fixed(e, cube_efficiency, score, cv, ownership), lo, hi);
}

// The inner nodes' form: the same value from the search's match context,
// which holds the two aways and the cube value. The root is never the
// Crawford game here (a Crawford root searches cubeless), so the score from
// the aways, post-Crawford flag included, is the root's score.
static inline float match_cubeful_emg_inner (const EvalResult* e, float cube_efficiency, CubeOwnership ownership,
                                             const EquityMatchContext* match_ctx) {
  CubeMatchScore score = cube_score_from_aways(match_ctx->my_away, match_ctx->opp_away);
  return match_cubeful_emg_fixed(e, cube_efficiency, &score, match_ctx->cube_value, ownership, 0);
}

} // namespace bgdb

#endif // BGDB_MATCH_CUBE_HPP
