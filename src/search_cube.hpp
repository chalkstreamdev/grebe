// search_cube.hpp
//
// The cube searches of the cubeful search spike (docs/specs/
// 2026-10-26-local-engine-cubeful-search.md). bgdb_eval_cube picks one by the
// cube method (bgdb_set_options, BGDB_CUBE_*). The full recursion is the
// default (docs/plans/completed/2026-11-09-local-engine-cube-adoption.md):
//
//   - The root method (bgdb_engine.cpp eval_cube_root) searches the five
//     probabilities with the cube left out and applies leaf_values below
//     once, at the root, to their average.
//   - The horizon (stage 1, search_horizon below) values every leaf with
//     Janowski's formula and averages those values up the tree. The formula
//     is not linear, so the average of the leaf values differs from the
//     value of the averaged probabilities: it keeps each leaf's cash and
//     each too-good leaf.
//   - The full recursion (stage 2, search_full below) is the horizon plus
//     the cube decision of the player on roll at every chance node below
//     the root. A node carries one value per cube level its subtree
//     reaches; Janowski's formula stays at the leaves.
//   - The leaf decision (BGDB_CUBE_LEAF, CubeLeafCtx leaf_decision) is the
//     full recursion plus the same cube decision at every leaf: the player
//     on roll there may double, and the leaf's value is the better of
//     Janowski's no double and the double (the take or the cash, whichever
//     the other side prefers), both from the leaf's probabilities. Without
//     it a leaf where the player on roll should cash keeps the formula's
//     no-double value, which x below 1 can put under the cash (Grebe
//     completeness plan Task 6b).
//
// Both searches keep the root method's tree. Every inner node picks its move
// by bgdb::search's key, at the root's cube as it stands, and the cube
// values follow those choices. So a cube method adds arithmetic, not net
// calls: its probabilities and leaf count equal the root method's.
//
// The values are in the doubler's view (CubeLeafCtx doubler), in the root's
// units: money values are equity per unit of the root's cube, match values
// are match-winning chances. For a cube decision the doubler is the root
// color (sp.root_color), the side on roll. For a searched checker candidate
// (bgdb_set_checker_method) the doubler is the opponent of the root color:
// the opponent is on roll at the candidate and owns the cube decision there.
// The tree stays bgdb::search's own, with the root color and its choice
// keys; only the values read each result flipped into the doubler's view
// (doubler_view). So the probabilities stay bgdb::search's bit for bit (Grebe
// cubeful checker search plan, Decision 4). A leaf carries two values, one
// per root branch:
//   - no double: the cube as it stands at the root;
//   - double/take: the cube doubled and owned by the opponent.
// leaf_values computes both, and the root method calls it too, so at 0-ply
// the horizon gives the root method's answer bit for bit. Money play uses
// HedgeHog's Janowski functions with the arguments of cube_decision.c
// cube_evaluate_double_capped (tests/test_native.cpp
// test_money_matches_hedgehog pins it). Match play uses
// match_cubeful_mwc_fixed (match_cube.hpp), HedgeHog's function with the
// corrected live take point. A finished game goes through the same
// functions, so the Jacoby rule and the match score apply to it too.
//
// A chance node averages the values in bgdb::search's roll order with its
// float32 weights (1 for a double, 2 otherwise, then 1 / total), so the
// native and WASM builds give the same bits.
//
// License: written from the published method (Janowski's cubeful equity,
// evaluated per leaf and averaged over the rolls, with a cube decision at
// each chance node) and from HedgeHog's MIT code. gnubg's source was not
// read for it.

#ifndef BGDB_SEARCH_CUBE_HPP
#define BGDB_SEARCH_CUBE_HPP

#include <cstring>

#include "search_reduced.hpp"
#include "match_cube.hpp"
#include "cube/cube_decision.h"

namespace bgdb {

// What a leaf needs to value the two root branches.
struct CubeLeafCtx {
  bool match;
  float x;                 // Janowski's cube efficiency
  CubeOwnership nd_own;    // the root's cube as it stands, from the doubler's view
  bool can_double;         // false: double/take is the no-double value, as at the root
  int jacoby;              // money only
  CubeMatchScore score;    // match only: the doubler's score
  int cube_value;          // match only: the root's cube value
  bool leaf_decision;      // BGDB_CUBE_LEAF: the player on roll decides the cube at every leaf too
  int doubler;             // the side whose cube decision the root's two values serve
};

// The two root branches' values of one node, in the doubler's view.
struct CubeValues {
  float no_double;
  float double_take;
};

// The leaf context for `doubler` at the root: BG_BLACK, the root color, for
// a cube decision; BG_WHITE for a checker candidate. score is the doubler's
// score, or null for money.
static inline CubeLeafCtx cube_leaf_ctx (const CubeState& cube, const CubeMatchScore* score, float x, int jacoby, int doubler) {
  CubeLeafCtx c;
  c.match = score != nullptr;
  c.x = x;
  c.doubler = doubler;
  c.nd_own = cube_ownership_for_player(&cube, (uint8_t)doubler);
  c.jacoby = c.match ? 0 : jacoby;
  c.cube_value = (int)cube.value;
  c.leaf_decision = false;
  if (c.match) {
    c.score = *score;
    c.can_double = cube_can_double_at_score(&cube, (uint8_t)doubler, score, CUBE_MAX_VALUE) != 0;
  } else {
    memset(&c.score, 0, sizeof(c.score));
    c.can_double = cube_can_double(&cube, (uint8_t)doubler, CUBE_MAX_VALUE) != 0;
  }
  return c;
}

// A result in the root's view (sp.root_color) as the doubler sees it. For a
// cube decision the two are one side, and the result passes unchanged.
static inline EvalResult doubler_view (const SearchParams& sp, const CubeLeafCtx& c, const EvalResult& e) {
  return c.doubler == sp.root_color ? e : eval_flip(&e);
}

// Cubeful match-winning chances, with the corrected live take point.
static inline float match_mwc (const CubeLeafCtx& c, const EvalResult& e, int cv, CubeOwnership own) {
  return match_cubeful_mwc_fixed(&e, c.x, &c.score, cv, own);
}

// No double and double/take for a result e in the doubler's view: the root
// method's values, and every leaf's under the horizon.
static inline CubeValues leaf_values (const CubeLeafCtx& c, const EvalResult& e) {
  CubeValues v;
  if (c.match) {
    v.no_double = match_mwc(c, e, c.cube_value, c.nd_own);
    v.double_take = c.can_double
      ? match_mwc(c, e, c.cube_value * 2, EQUITY_OPPONENT_OWNS)
      : v.no_double;
  } else {
    v.no_double = cubeful_equity_by_ownership_jacoby(&e, c.x, c.nd_own, c.jacoby);
    v.double_take = c.can_double
      ? 2.0f * cubeful_equity_by_ownership(&e, c.x, EQUITY_OPPONENT_OWNS)
      : v.no_double;
  }
  return v;
}

// A searched node: the averaged probabilities, which give the keys and the
// reported probabilities, and beside them the averaged cube values.
struct CubeNode {
  EvalResult probs;
  CubeValues values;
};

// e is in the root's view; the values are in the doubler's.
static inline CubeNode cube_leaf (const SearchParams& sp, const CubeLeafCtx& ctx, const EvalResult& e) {
  CubeNode n;
  n.probs = e;
  n.values = leaf_values(ctx, doubler_view(sp, ctx, e));
  return n;
}

// Stage 1: bgdb::search step for step, with the values beside the
// probabilities. At a leaf, and for the child best_child chooses at
// depth == 1, the values are that result's leaf_values. The children the
// search discards need no values, because the move choices are bgdb::search's.
static inline CubeNode search_horizon (const SearchParams& sp, const CubeLeafCtx& ctx, BoardState state, int stm, int depth) {
  EvalResult terminal;
  if (eval_terminal_position(state, (uint8_t)sp.root_color, &terminal)) return cube_leaf(sp, ctx, terminal);

  if (depth <= 0) {
    EvalResult e = sp.leaf(state, stm, sp.eval_ctx);
    if (stm != sp.root_color) e = eval_flip(&e);
    return cube_leaf(sp, ctx, e);
  }

  EvalResult agg = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, NN_OUTPUT_MODE_NESTED};
  float no_double = 0.0f, double_take = 0.0f;
  float total_weight = 0.0f;
  BoardState successors[MAX_SUCCESSOR_STATES];
  EvalResult children[MAX_SUCCESSOR_STATES];
  const bool reduce = !sp.full_width && depth > 1;

  for (int d1 = 1; d1 <= 6; d1++) {
    for (int d2 = d1; d2 <= 6; d2++) {
      float weight = (d1 == d2) ? 1.0f : 2.0f;
      int n = explore_delta(state, stm, (uint8_t)d1, (uint8_t)d2, successors);

      CubeNode roll;
      if (n <= 0) {
        // Forced pass: the same state with the other side to move.
        roll = search_horizon(sp, ctx, state, 1 - stm, depth - 1);
      } else if (reduce) {
        // gnubg's reduction: choose by 0-ply, search only the choice deeper.
        eval_children_0ply(sp, successors, n, 1 - stm, children);
        roll = search_horizon(sp, ctx, successors[best_child(sp, children, n, stm)], 1 - stm, depth - 1);
      } else if (depth == 1) {
        // The children are leaves.
        eval_children_0ply(sp, successors, n, 1 - stm, children);
        roll = cube_leaf(sp, ctx, children[best_child(sp, children, n, stm)]);
      } else {
        float best_key = -1e30f;
        for (int i = 0; i < n; i++) {
          CubeNode child = search_horizon(sp, ctx, successors[i], 1 - stm, depth - 1);
          float key = choice_key(sp, &child.probs, stm);
          if (i == 0 || key > best_key) {
            best_key = key;
            roll = child;
          }
        }
      }

      acc_add_weighted(&agg, &roll.probs, weight);
      no_double += roll.values.no_double * weight;
      double_take += roll.values.double_take * weight;
      total_weight += weight;
    }
  }

  CubeNode out;
  if (total_weight > 0.0f) {
    float inv = 1.0f / total_weight;
    acc_scale(&agg, inv);
    no_double *= inv;
    double_take *= inv;
  }
  out.probs = agg;
  out.values.no_double = no_double;
  out.values.double_take = double_take;
  return out;
}

// ── Stage 2: the full recursion ───────────────────────────────────────

// A cube state below the root: the cube's value as a multiple of the root's
// cube, and its owner. The root's no-double state is {1, the root's owner};
// its double/take state is {2, the doubler's opponent}.
struct CubeLevel {
  int mult;
  CubeOwner owner;
};

// Every chance level can at most double the states below it, so ply 4 needs
// at most 16. bgdb_eval_cube refuses a deeper full recursion.
#define BGDB_MAX_CUBE_LEVELS 16
#define BGDB_FULL_MAX_PLY 4

struct CubeLevels {
  int n;
  CubeLevel s[BGDB_MAX_CUBE_LEVELS];
};

// The index of a level in `levels`, added when new.
static inline int add_level (CubeLevels& levels, CubeLevel l) {
  for (int i = 0; i < levels.n; i++) if (levels.s[i].mult == l.mult && levels.s[i].owner == l.owner) return i;
  levels.s[levels.n] = l;
  return levels.n++;
}

// A level as HedgeHog's cube state: the absolute cube value. The caller has
// checked that the value fits the cube's byte (below CUBE_MAX_VALUE).
static inline CubeState cube_state_of (const CubeLeafCtx& c, CubeLevel l) {
  CubeState s;
  s.value = (uint8_t)(c.cube_value * l.mult);
  s.owner = l.owner;
  return s;
}

// May `player` double at this level? The cube cap first, then HedgeHog's
// availability rule. At a match score the rule reads the score from the
// side that doubles, so the opponent's check passes the flipped score:
// with the doubler's score, a post-Crawford leader would get a double they
// do not have.
static inline bool may_double (const CubeLeafCtx& c, CubeLevel l, int player) {
  if (c.cube_value * l.mult >= CUBE_MAX_VALUE) return false;
  CubeState s = cube_state_of(c, l);
  if (!c.match) return cube_can_double(&s, (uint8_t)player, CUBE_MAX_VALUE) != 0;
  CubeMatchScore score = player == c.doubler ? c.score : cube_score_flip(&c.score);
  return cube_can_double_at_score(&s, (uint8_t)player, &score, CUBE_MAX_VALUE) != 0;
}

// A level's value of a result e in the doubler's view: money in units of
// the root's cube, match play in match-winning chances. The root's own two
// states give leaf_values' numbers bit for bit, so the full recursion equals
// the horizon wherever no inner decision exists. Jacoby can only apply at
// mult 1: every doubled level is a turned cube.
static inline float level_value (const CubeLeafCtx& c, const EvalResult& e, CubeLevel l) {
  CubeState s;
  s.value = 1;
  s.owner = l.owner;
  CubeOwnership own = cube_ownership_for_player(&s, (uint8_t)c.doubler);
  if (c.match) return match_mwc(c, e, c.cube_value * l.mult, own);
  if (l.mult == 1) return cubeful_equity_by_ownership_jacoby(&e, c.x, own, c.jacoby);
  return (float)l.mult * cubeful_equity_by_ownership(&e, c.x, own);
}

// The cash when `player` doubles at this level and the other side passes,
// in the doubler's view: the passer gives up the level's cube.
static inline float level_cash (const CubeLeafCtx& c, CubeLevel l, int player) {
  int points = c.cube_value * l.mult;
  if (!c.match) return player == c.doubler ? (float)l.mult : -(float)l.mult;
  int my_away = c.score.match_length - c.score.my_score;
  int opp_away = c.score.match_length - c.score.opp_score;
  return met_after_points_ex(my_away, opp_away, player == c.doubler ? points : -points, c.score.post_crawford ? 1 : 0);
}

static inline void level_values (const CubeLeafCtx& c, const EvalResult& e, const CubeLevels& levels, float* out) {
  for (int i = 0; i < levels.n; i++) out[i] = level_value(c, e, levels.s[i]);
}

// The levels a node needs where stm decides the cube: each wanted level, and
// the level stm's double makes from it (doubled[i], or -1 where stm may not
// double, or where the level table is full).
static inline CubeLevels levels_with_doubles (const CubeLeafCtx& ctx, const CubeLevels& want, int stm, int* doubled) {
  CubeLevels need = want;
  for (int i = 0; i < want.n; i++) {
    doubled[i] = -1;
    if (!may_double(ctx, want.s[i], stm)) continue;
    CubeLevel d = {want.s[i].mult * 2, stm == BG_BLACK ? CUBE_OWNED_BY_WHITE : CUBE_OWNED_BY_BLACK};
    if (need.n >= BGDB_MAX_CUBE_LEVELS) continue;
    doubled[i] = add_level(need, d);
  }
  return need;
}

// stm's cube decision on each wanted level, from the values after it
// (`after`, indexed like levels_with_doubles' result): no double is the
// level's own value; a double is the doubled level, owned by the other side,
// or the cash, whichever the other side prefers. The better of the two for
// stm: a maximum at the doubler's nodes and a minimum at the opponent's.
// Take and pass follow cube_opponent_takes: at exact indifference the other
// side passes.
static inline void decide_levels (const SearchParams& sp, const CubeLeafCtx& ctx, int stm, const CubeLevels& want,
                                  const int* doubled, const float* after, float* out) {
  for (int i = 0; i < want.n; i++) {
    float no_double = after[i];
    if (doubled[i] < 0) {
      out[i] = no_double;
      continue;
    }
    float take = after[doubled[i]];
    float cash = level_cash(ctx, want.s[i], stm);
    if (stm == ctx.doubler) {
      float doubled_value = take < cash ? take : cash;          // the opponent minimizes
      out[i] = doubled_value > no_double ? doubled_value : no_double;
    } else {
      float doubled_value = take > cash ? take : cash;          // the doubler maximizes
      out[i] = doubled_value < no_double ? doubled_value : no_double;
    }
  }
}

// A leaf's values, stm to roll there, e in the root's view: Janowski's
// formula per level, and under the leaf decision stm's cube decision on it.
static inline void leaf_level_values (const SearchParams& sp, const CubeLeafCtx& ctx, const EvalResult& e, int stm,
                                      const CubeLevels& want, float* out) {
  const EvalResult d = doubler_view(sp, ctx, e);
  if (!ctx.leaf_decision) {
    level_values(ctx, d, want, out);
    return;
  }
  int doubled[BGDB_MAX_CUBE_LEVELS];
  CubeLevels need = levels_with_doubles(ctx, want, stm, doubled);
  float after[BGDB_MAX_CUBE_LEVELS];
  level_values(ctx, d, need, after);
  decide_levels(sp, ctx, stm, want, doubled, after, out);
}

static inline EvalResult search_full_roll (const SearchParams& sp, const CubeLeafCtx& ctx, BoardState state, int stm, int depth,
                                           const CubeLevels& levels, float* out);

// A node below the root, stm to roll: the values of `want`'s levels before
// the roll. stm decides the cube first wherever stm may double: no double
// is the level's value after the roll; a double is the doubled level, owned
// by the other side, or the cash, whichever the other side prefers. The
// node's value is the better of the two for stm: a maximum at the doubler's
// nodes and a minimum at the opponent's. Take and pass follow
// cube_opponent_takes: at exact indifference the other side passes.
static inline EvalResult search_full_node (const SearchParams& sp, const CubeLeafCtx& ctx, BoardState state, int stm, int depth,
                                           const CubeLevels& want, float* out) {
  EvalResult terminal;
  if (eval_terminal_position(state, (uint8_t)sp.root_color, &terminal)) {
    level_values(ctx, doubler_view(sp, ctx, terminal), want, out);
    return terminal;
  }
  if (depth <= 0) {
    EvalResult e = sp.leaf(state, stm, sp.eval_ctx);
    if (stm != sp.root_color) e = eval_flip(&e);
    leaf_level_values(sp, ctx, e, stm, want, out);
    return e;
  }

  // The levels the roll needs: each wanted level, and the level stm's double makes.
  int doubled[BGDB_MAX_CUBE_LEVELS];
  CubeLevels need = levels_with_doubles(ctx, want, stm, doubled);
  float after[BGDB_MAX_CUBE_LEVELS];
  EvalResult probs = search_full_roll(sp, ctx, state, stm, depth, need, after);
  decide_levels(sp, ctx, stm, want, doubled, after, out);
  return probs;
}

// A chance node's roll, stm to roll: bgdb::search's loop with a value per
// level beside the probabilities. Each roll's child is the one bgdb::search
// chooses, and every level takes that child's values; its subtree values
// every level the node needs, so the net runs once per leaf whatever the
// number of levels. Choosing a child per level, or searching more
// candidates, made the match cell worse and left money unchanged (cube
// improvements § 8), so neither is built.
static inline EvalResult search_full_roll (const SearchParams& sp, const CubeLeafCtx& ctx, BoardState state, int stm, int depth,
                                           const CubeLevels& levels, float* out) {
  EvalResult agg = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, NN_OUTPUT_MODE_NESTED};
  float sum[BGDB_MAX_CUBE_LEVELS];
  for (int i = 0; i < levels.n; i++) sum[i] = 0.0f;
  float total_weight = 0.0f;
  BoardState successors[MAX_SUCCESSOR_STATES];
  EvalResult children[MAX_SUCCESSOR_STATES];
  const bool reduce = !sp.full_width && depth > 1;

  for (int d1 = 1; d1 <= 6; d1++) {
    for (int d2 = d1; d2 <= 6; d2++) {
      float weight = (d1 == d2) ? 1.0f : 2.0f;
      int n = explore_delta(state, stm, (uint8_t)d1, (uint8_t)d2, successors);

      EvalResult roll;
      float values[BGDB_MAX_CUBE_LEVELS];
      if (n <= 0) {
        // Forced pass: the same state with the other side to move.
        roll = search_full_node(sp, ctx, state, 1 - stm, depth - 1, levels, values);
      } else if (reduce) {
        // gnubg's reduction: choose by 0-ply, search only the choice deeper.
        eval_children_0ply(sp, successors, n, 1 - stm, children);
        roll = search_full_node(sp, ctx, successors[best_child(sp, children, n, stm)], 1 - stm, depth - 1, levels, values);
      } else if (depth == 1) {
        // The children are leaves.
        eval_children_0ply(sp, successors, n, 1 - stm, children);
        roll = children[best_child(sp, children, n, stm)];
        leaf_level_values(sp, ctx, roll, 1 - stm, levels, values);
      } else {
        float best_key = -1e30f;
        for (int i = 0; i < n; i++) {
          float child_values[BGDB_MAX_CUBE_LEVELS];
          EvalResult child = search_full_node(sp, ctx, successors[i], 1 - stm, depth - 1, levels, child_values);
          float key = choice_key(sp, &child, stm);
          if (i == 0 || key > best_key) {
            best_key = key;
            roll = child;
            memcpy(values, child_values, sizeof(float) * (size_t)levels.n);
          }
        }
      }

      acc_add_weighted(&agg, &roll, weight);
      for (int i = 0; i < levels.n; i++) sum[i] += values[i] * weight;
      total_weight += weight;
    }
  }

  if (total_weight > 0.0f) {
    float inv = 1.0f / total_weight;
    acc_scale(&agg, inv);
    for (int i = 0; i < levels.n; i++) sum[i] *= inv;
  }
  for (int i = 0; i < levels.n; i++) out[i] = sum[i];
  return agg;
}

// Stage 2 at the root, the doubler to roll: no double and double/take. The
// root's own decision is the caller's, so the root takes no cube action
// here; every node below it does. The no-double level keeps the root's
// owner, whichever of the three it is: a checker candidate meets a cube that
// the doubler's opponent owns whenever the mover owns it.
static inline CubeNode search_full (const SearchParams& sp, const CubeLeafCtx& ctx, BoardState state, int depth) {
  CubeLevels levels;
  levels.n = 0;
  CubeLevel nd = {1, cube_owner_for_ownership(ctx.nd_own, (uint8_t)ctx.doubler)};
  CubeLevel dt = {2, ctx.doubler == BG_BLACK ? CUBE_OWNED_BY_WHITE : CUBE_OWNED_BY_BLACK};
  add_level(levels, nd);
  if (ctx.can_double) add_level(levels, dt);

  float values[BGDB_MAX_CUBE_LEVELS];
  CubeNode out;
  EvalResult terminal;
  if (eval_terminal_position(state, (uint8_t)sp.root_color, &terminal)) {
    out.probs = terminal;
    level_values(ctx, doubler_view(sp, ctx, terminal), levels, values);
  } else if (depth <= 0) {
    out.probs = sp.leaf(state, ctx.doubler, sp.eval_ctx);
    if (ctx.doubler != sp.root_color) out.probs = eval_flip(&out.probs);
    level_values(ctx, doubler_view(sp, ctx, out.probs), levels, values);
  } else {
    out.probs = search_full_roll(sp, ctx, state, ctx.doubler, depth, levels, values);
  }
  out.values.no_double = values[0];
  out.values.double_take = ctx.can_double ? values[1] : values[0];
  return out;
}

} // namespace bgdb

#endif // BGDB_SEARCH_CUBE_HPP
