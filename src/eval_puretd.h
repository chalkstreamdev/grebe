/*
 * eval_puretd.h - The PureTD five-output net as a HedgeHog leaf evaluator.
 *
 * HedgeHog's search takes any leaf of type
 *     EvalResult (*)(BoardState state, int color, void* ctx)
 * returning the five cumulative probabilities from `color`'s view. This
 * adapter is that leaf for PureTD's cubeless prob5 net: it encodes the board
 * with PureTD's perspective196 encoder (ported exactly from encoding.py),
 * runs the net, and applies Grebe's outcome rules to the five outputs
 * (outcome_rules.h): they zero the gammons and backgammons that the board
 * rules out and keep the nested outcomes in order.
 *
 * Two forward passes compute the net: the SIMD pass (nn_simd.h, the
 * default) and the vendored nn_eval.c scalar pass. They differ by rounding
 * only. The lever switch (puretd_set_options) picks one at run time, so
 * one build times both.
 *
 * A finished game is answered exactly, never by the net. A bearoff-class
 * position is answered by the one-sided table when one is attached
 * (Task 5, bearoff_os.h).
 *
 * Board orientation: HedgeHog's BLACK moves 25 -> 0 with its home on 1..6
 * and its bar on pip 25; WHITE moves 0 -> 25 with its home on 19..24 and its
 * bar on pip 0. The on-roll player's point p is pip p for BLACK and pip 25 - p
 * for WHITE.
 */

#ifndef BGDB_EVAL_PURETD_H
#define BGDB_EVAL_PURETD_H

#include <cstddef>
#include <cstdint>
#include "backgammon.hpp"
#include "eval/eval_types.h"

extern "C" {
#include "nn_eval.h"
}
#include "nn_simd.h"

struct BearoffTable;

#define PURETD_FEATURES 196

struct PuretdEval {
  NNModel model;                 /* the scalar pass's net */
  bgdb_nn* nn;                   /* the SIMD pass's packed net */
  const BearoffTable* bearoff;   /* NULL: the net answers everywhere */
  uint64_t leaf_calls;           /* net forward passes, for timing notes */
  int simd, sparse, batch, tile; /* the lever switch (puretd_set_options) */
  float* batch_x;                /* puretd_leaf_batch: BGDB_NN_CHUNK encoded rows */
  float* batch_raw;              /* puretd_leaf_batch: their sigmoid outputs */
  uint64_t mixed_batches;        /* batch calls with both table rows and net rows, for the tests */
};

/* Load the net from a BGNV buffer. Returns 0 on success. Sets the default
 * levers: simd 1, sparse 1, batch 1, tile 4. */
int puretd_open (PuretdEval* ev, const uint8_t* weights, size_t len);
void puretd_close (PuretdEval* ev);

/* The lever switch. simd: 1 the SIMD pass, 0 nn_eval.c. sparse: the SIMD
 * pass's zero-skipping lists. batch: the search evaluates a node's leaf
 * children in one call. tile: the SIMD pass's tile height, 1..4. Returns 0,
 * or -1 on a value out of range. */
int puretd_set_options (PuretdEval* ev, int simd, int sparse, int batch, int tile);

/* perspective196 features of `state` with `color` as the side to move. */
void puretd_encode (BoardState state, int color, float out[PURETD_FEATURES]);

/* The leaf: five probabilities from `color`'s view. ctx is a PuretdEval*. */
EvalResult puretd_leaf (BoardState state, int color, void* ctx);

/* The leaf for n states at once, `color` to move in each: out[i] is exactly
 * what puretd_leaf (states[i], color, ctx) gives. The net rows run through
 * the SIMD pass in blocks of BGDB_NN_CHUNK; a finished game and a table
 * position never reach the net. With simd off, it calls puretd_leaf per
 * state. */
void puretd_leaf_batch (const BoardState* states, int n, int color, void* ctx, EvalResult* out);

#endif
