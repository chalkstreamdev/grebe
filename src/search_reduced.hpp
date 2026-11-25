// search_reduced.hpp
//
// HedgeHog's community expectiminimax (vendor/hedgehog/src/search/
// search_community.hpp, MIT) with gnubg's reduction added beside it.
//
// The community search is FULL WIDTH: at every inner node every successor of
// every roll is searched to the full remaining depth. At 2-ply that is about
// 21 x 20 x 21 x 20 ~ 176,000 leaf evaluations per root candidate - minutes
// per decision in a browser with a 562k-parameter net. gnubg reduces the
// work: at an inner node it picks the move with a 0-ply evaluation and
// searches only that move deeper, about 21 x 20 + 21 x 21 x 20 ~ 9,200 leaves
// per candidate at 2-ply. `full_width` selects between the two:
//
//   - full_width = 1: identical to search_community.hpp's search().
//   - full_width = 0: at a node with depth > 1, each roll's successors are
//     ranked by a 0-ply evaluation (the same keys the original ranks by:
//     cubeful when a cube is live, match-aware when match_ctx is set) and
//     only the best is searched to depth - 1. At depth == 1 the two are the
//     same search, because the successors are leaves anyway.
//
// One more change from the original, in both modes: a finished game is
// returned exactly at any depth. The original only reaches a terminal
// position through the leaf; at depth > 0 it would roll on for the loser.
//
// Batched leaves: where a node's children are all evaluated at 0-ply (the
// reduced branch's ranking, and the full-width branch at depth == 1),
// eval_children_0ply hands them to the leaf in one call when sp.batch is
// set. The result is the same as one leaf call per child.
//
// Copied rather than included because the original header pulls in
// HedgeHog's own network code, which this engine does not use.

#ifndef BGDB_SEARCH_REDUCED_HPP
#define BGDB_SEARCH_REDUCED_HPP

#include "backgammon.hpp"
#include "eval/equity.h"
#include "eval/eval_terminal.h"
#include "explore/explore_delta.h"
#include "cube/cubeful_equity.h"
#include "match_cube.hpp"

namespace bgdb {

typedef EvalResult (*LeafFn)(BoardState, int, void*);
// n states, the same side to move in each -> out[n], as n LeafFn calls.
typedef void (*BatchFn)(const BoardState*, int, int, void*, EvalResult*);

// stm's equity from a result stored in root's POV (search_community.hpp).
static inline float equity_for_stm (
    const EvalResult* root_pov, int root_color, int stm,
    const EquityMatchContext* match_ctx
) {
  if (stm == root_color) return eval_equity_match(root_pov, match_ctx);
  EvalResult flipped = eval_flip(root_pov);
  if (match_ctx == nullptr) return eval_equity(&flipped);
  EquityMatchContext flipped_ctx = equity_match_flip(match_ctx);
  return eval_equity_match(&flipped, &flipped_ctx);
}

// Cubeful variant of equity_for_stm (search_community.hpp). In match play
// it is the MET-exact value on the corrected take point (match_cube.hpp
// match_cubeful_emg_inner), not HedgeHog's linear overlay
// cubeful_equity_match (Grebe completeness plan Task 2). Money play is
// HedgeHog's: cubeful_equity_match with no match context is
// cubeful_equity_by_ownership.
static inline float cubeful_equity_for_stm (
    const EvalResult* root_pov, int root_color, int stm,
    const CubeState* cube, float cube_efficiency,
    const EquityMatchContext* match_ctx
) {
  CubeOwnership ownership = cube_ownership_for_player(cube, (uint8_t)stm);
  if (stm == root_color) {
    return match_ctx ? match_cubeful_emg_inner(root_pov, cube_efficiency, ownership, match_ctx)
                     : cubeful_equity_match(root_pov, cube_efficiency, ownership, match_ctx);
  }
  EvalResult flipped = eval_flip(root_pov);
  if (match_ctx == nullptr) return cubeful_equity_by_ownership(&flipped, cube_efficiency, ownership);
  EquityMatchContext flipped_ctx = equity_match_flip(match_ctx);
  return match_cubeful_emg_inner(&flipped, cube_efficiency, ownership, &flipped_ctx);
}

static inline void acc_add_weighted (EvalResult* acc, const EvalResult* src, float weight) {
  acc->win += src->win * weight;
  acc->gammon_win += src->gammon_win * weight;
  acc->bg_win += src->bg_win * weight;
  acc->gammon_loss += src->gammon_loss * weight;
  acc->bg_loss += src->bg_loss * weight;
}

static inline void acc_scale (EvalResult* acc, float inv_total) {
  acc->win *= inv_total;
  acc->gammon_win *= inv_total;
  acc->bg_win *= inv_total;
  acc->gammon_loss *= inv_total;
  acc->bg_loss *= inv_total;
}

struct SearchParams {
  LeafFn leaf;
  BatchFn batch;                      // nullptr: one position at a time
  void* eval_ctx;
  int root_color;
  const CubeState* cube;              // nullptr: cubeless interior choices
  float cube_efficiency;
  const EquityMatchContext* match_ctx;  // nullptr: money game
  int full_width;
};

static inline float choice_key (const SearchParams& sp, const EvalResult* child, int stm) {
  return sp.cube
    ? cubeful_equity_for_stm(child, sp.root_color, stm, sp.cube, sp.cube_efficiency, sp.match_ctx)
    : equity_for_stm(child, sp.root_color, stm, sp.match_ctx);
}

// For each i, what search (sp, states[i], stm, 0) gives: a finished game in
// root_color's POV, or else the leaf for stm, flipped to root_color's POV.
// With sp.batch set, every leaf comes from one batch call. The batch answers
// a finished game in stm's POV; that answer is replaced here.
static inline void eval_children_0ply (const SearchParams& sp, const BoardState* states, int n, int stm, EvalResult* out) {
  if (sp.batch) sp.batch(states, n, stm, sp.eval_ctx, out);
  for (int i = 0; i < n; i++) {
    if (eval_terminal_position(states[i], (uint8_t)sp.root_color, &out[i])) continue;
    if (!sp.batch) out[i] = sp.leaf(states[i], stm, sp.eval_ctx);
    if (stm != sp.root_color) out[i] = eval_flip(&out[i]);
  }
}

// The child stm chooses: the first with the highest key.
static inline int best_child (const SearchParams& sp, const EvalResult* children, int n, int stm) {
  int best_i = 0;
  float best_key = -1e30f;
  for (int i = 0; i < n; i++) {
    float key = choice_key(sp, &children[i], stm);
    if (i == 0 || key > best_key) {
      best_key = key;
      best_i = i;
    }
  }
  return best_i;
}

// Core recursive search. Returns EvalResult in root_color's POV.
static inline EvalResult search (const SearchParams& sp, BoardState state, int stm, int depth) {
  EvalResult terminal;
  if (eval_terminal_position(state, (uint8_t)sp.root_color, &terminal)) return terminal;

  if (depth <= 0) {
    EvalResult e = sp.leaf(state, stm, sp.eval_ctx);
    if (stm != sp.root_color) e = eval_flip(&e);
    return e;
  }

  EvalResult agg = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, NN_OUTPUT_MODE_NESTED};
  float total_weight = 0.0f;
  BoardState successors[MAX_SUCCESSOR_STATES];
  EvalResult children[MAX_SUCCESSOR_STATES];
  const bool reduce = !sp.full_width && depth > 1;

  for (int d1 = 1; d1 <= 6; d1++) {
    for (int d2 = d1; d2 <= 6; d2++) {
      float weight = (d1 == d2) ? 1.0f : 2.0f;
      int n = explore_delta(state, stm, (uint8_t)d1, (uint8_t)d2, successors);

      EvalResult roll_result;
      if (n <= 0) {
        // Forced pass: the same state with the other side to move.
        roll_result = search(sp, state, 1 - stm, depth - 1);
      } else if (reduce) {
        // gnubg's reduction: choose by 0-ply, search only the choice deeper.
        eval_children_0ply(sp, successors, n, 1 - stm, children);
        roll_result = search(sp, successors[best_child(sp, children, n, stm)], 1 - stm, depth - 1);
      } else if (depth == 1) {
        // The children are leaves.
        eval_children_0ply(sp, successors, n, 1 - stm, children);
        roll_result = children[best_child(sp, children, n, stm)];
      } else {
        EvalResult best = {0, 0, 0, 0, 0, 0, NN_OUTPUT_MODE_NESTED};
        float best_key = -1e30f;
        for (int i = 0; i < n; i++) {
          EvalResult child = search(sp, successors[i], 1 - stm, depth - 1);
          float key = choice_key(sp, &child, stm);
          if (i == 0 || key > best_key) {
            best_key = key;
            best = child;
          }
        }
        roll_result = best;
      }

      acc_add_weighted(&agg, &roll_result, weight);
      total_weight += weight;
    }
  }

  if (total_weight > 0.0f) acc_scale(&agg, 1.0f / total_weight);
  return agg;
}

} // namespace bgdb

#endif // BGDB_SEARCH_REDUCED_HPP
