/*
 * nn_simd.h - The batched SIMD forward pass for the PureTD net.
 *
 * The same net as nn_eval.c's forward pass, packed for 4-lane vectors. The
 * port is PureTD's generic-vector pass (see nn_simd.c), so it compiles to
 * SSE natively and to WASM SIMD under -msimd128, and both builds give the
 * same bits.
 *
 * The result differs from nn_eval.c by rounding only: this pass adds each
 * bias after the dot product, nn_eval.c before it. A row's result does not
 * depend on the batch, the tile or the zero-skipping lists it ran with.
 *
 * Not thread-safe: the pass holds scratch buffers. One per engine.
 */

#ifndef BGDB_NN_SIMD_H
#define BGDB_NN_SIMD_H

#ifdef __cplusplus
extern "C" {
#endif

/* nn_eval.h has no C++ guard of its own. */
#include "nn_eval.h"

/* Rows per internal block. A batch of more rows runs in blocks of this size. */
#define BGDB_NN_CHUNK 96

/* The largest tile height (rows per micro-kernel). */
#define BGDB_NN_TILE_MAX 4

typedef struct bgdb_nn bgdb_nn;

/* Packs the weights of a loaded model. NULL on failure. Defaults: sparse 1,
 * tile BGDB_NN_TILE_MAX. */
bgdb_nn* bgdb_nn_create (const NNModel* m);
void bgdb_nn_destroy (bgdb_nn* b);

/* sparse: 1 walks per-tile lists of the nonzero inputs, 0 walks every input.
 * tile: rows per micro-kernel, 1 .. BGDB_NN_TILE_MAX. */
void bgdb_nn_set (bgdb_nn* b, int sparse, int tile);

/* n rows of x (row stride ldx floats) -> out[n * 5]: the sigmoid outputs,
 * before the outcome rules (outcome_rules.h). */
void bgdb_nn_forward (bgdb_nn* b, const float* x, int ldx, int n, float* out);

#ifdef __cplusplus
}
#endif

#endif
