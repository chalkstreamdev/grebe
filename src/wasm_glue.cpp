/*
 * wasm_glue.cpp - Struct layout for the JS wrapper (js/engine.mjs).
 *
 * The wrapper reads and writes the ABI structs in WASM memory. Rather than
 * hard-coding their offsets in JS, it asks for them once at load, so a field
 * added to bgdb_engine.h cannot silently shift what the JS side reads.
 */

#include <cstddef>
#include <cstdint>
#include "bgdb_engine.h"

extern "C" {

int bgdb_sizeof_pos () { return (int)sizeof(bgdb_pos); }
int bgdb_sizeof_checker_result () { return (int)sizeof(bgdb_checker_result); }
int bgdb_sizeof_cube_result () { return (int)sizeof(bgdb_cube_result); }

/* Writes the offsets the wrapper needs, in this order, and returns the count. */
int bgdb_layout (int32_t* out) {
  int n = 0;
  out[n++] = (int32_t)sizeof(bgdb_pos);
  out[n++] = (int32_t)offsetof(bgdb_pos, me);
  out[n++] = (int32_t)offsetof(bgdb_pos, opp);
  out[n++] = (int32_t)offsetof(bgdb_pos, me_bar);
  out[n++] = (int32_t)offsetof(bgdb_pos, opp_bar);
  out[n++] = (int32_t)offsetof(bgdb_pos, me_off);
  out[n++] = (int32_t)offsetof(bgdb_pos, opp_off);
  out[n++] = (int32_t)offsetof(bgdb_pos, cube_value);
  out[n++] = (int32_t)offsetof(bgdb_pos, cube_owner);
  out[n++] = (int32_t)offsetof(bgdb_pos, me_away);
  out[n++] = (int32_t)offsetof(bgdb_pos, opp_away);
  out[n++] = (int32_t)offsetof(bgdb_pos, crawford);
  out[n++] = (int32_t)offsetof(bgdb_pos, jacoby);
  out[n++] = (int32_t)offsetof(bgdb_pos, cube_efficiency);

  out[n++] = (int32_t)sizeof(bgdb_play);
  out[n++] = (int32_t)offsetof(bgdb_play, nmoves);
  out[n++] = (int32_t)offsetof(bgdb_play, moves);
  out[n++] = (int32_t)offsetof(bgdb_play, successor);
  out[n++] = (int32_t)offsetof(bgdb_play, probs);
  out[n++] = (int32_t)offsetof(bgdb_play, cubeless_equity);
  out[n++] = (int32_t)offsetof(bgdb_play, cubeful_equity);
  out[n++] = (int32_t)offsetof(bgdb_play, eval_ply);

  out[n++] = (int32_t)sizeof(bgdb_checker_result);
  out[n++] = (int32_t)offsetof(bgdb_checker_result, nplays);
  out[n++] = (int32_t)offsetof(bgdb_checker_result, plays);
  out[n++] = (int32_t)offsetof(bgdb_checker_result, leaf_calls);

  out[n++] = (int32_t)sizeof(bgdb_cube_result);
  out[n++] = (int32_t)offsetof(bgdb_cube_result, probs);
  out[n++] = (int32_t)offsetof(bgdb_cube_result, no_double);
  out[n++] = (int32_t)offsetof(bgdb_cube_result, double_take);
  out[n++] = (int32_t)offsetof(bgdb_cube_result, double_pass);
  out[n++] = (int32_t)offsetof(bgdb_cube_result, verdict);
  out[n++] = (int32_t)offsetof(bgdb_cube_result, leaf_calls);
  return n;
}

}  // extern "C"
