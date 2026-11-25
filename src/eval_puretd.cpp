/*
 * eval_puretd.cpp - The PureTD leaf (see eval_puretd.h).
 */

#include "eval_puretd.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>

#include "eval/eval_terminal.h"
#include "bearoff_os.h"
#include "outcome_rules.h"

int puretd_open (PuretdEval* ev, const uint8_t* weights, size_t len) {
  memset(ev, 0, sizeof(*ev));

  // nn_load reads a path. Under Emscripten /tmp is MEMFS, natively it is
  // $TMPDIR or the real /tmp, so one code path serves both and nn_eval.c's
  // loader stays as PureTD wrote it.
  const char* dir = getenv("TMPDIR");
  char path[4096];
  snprintf(path, sizeof(path), "%s/bgdb-net-XXXXXX", dir && *dir ? dir : "/tmp");
  int fd = mkstemp(path);
  if (fd < 0) return -1;
  size_t done = 0;
  while (done < len) {
    ssize_t n = write(fd, weights + done, len - done);
    if (n <= 0) { close(fd); unlink(path); return -1; }
    done += (size_t)n;
  }
  close(fd);
  int rc = nn_load(&ev->model, path);
  unlink(path);
  if (rc != 0) return rc;
  if (ev->model.output_mode != NN_OUTPUT_PROB5 || ev->model.input_size != PURETD_FEATURES ||
      strcmp(ev->model.encoder_name, "perspective196") != 0) {
    nn_free(&ev->model);
    return -2;
  }

  // The SIMD pass packs its own copy of the weights. The scalar pass keeps
  // the NNModel, about 2.2 MB more per engine.
  ev->nn = bgdb_nn_create(&ev->model);
  ev->batch_x = (float*)malloc(sizeof(float) * BGDB_NN_CHUNK * PURETD_FEATURES);
  ev->batch_raw = (float*)malloc(sizeof(float) * BGDB_NN_CHUNK * NN_PROB5_OUTPUTS);
  if (!ev->nn || !ev->batch_x || !ev->batch_raw) {
    puretd_close(ev);
    return -1;
  }
  puretd_set_options(ev, 1, 1, 1, BGDB_NN_TILE_MAX);
  return 0;
}

void puretd_close (PuretdEval* ev) {
  bgdb_nn_destroy(ev->nn);
  free(ev->batch_x);
  free(ev->batch_raw);
  nn_free(&ev->model);
}

int puretd_set_options (PuretdEval* ev, int simd, int sparse, int batch, int tile) {
  auto bit = [](int v) { return v == 0 || v == 1; };
  if (!bit(simd) || !bit(sparse) || !bit(batch) || tile < 1 || tile > BGDB_NN_TILE_MAX) return -1;
  ev->simd = simd;
  ev->sparse = sparse;
  ev->batch = batch;
  ev->tile = tile;
  bgdb_nn_set(ev->nn, sparse, tile);
  return 0;
}

// encoding.py _encode_checkers: a 4-unit thermometer, the 4th unit counting
// checkers past three in halves.
static inline void encode_checkers (float* x, int count) {
  if (count >= 1) x[0] = 1.0f;
  if (count >= 2) x[1] = 1.0f;
  if (count >= 3) {
    x[2] = 1.0f;
    if (count >= 4) x[3] = (float)(count - 3) * 0.5f;
  }
}

void puretd_encode (BoardState state, int color, float out[PURETD_FEATURES]) {
  BoardDecode d;
  bg_decode(state, &d);
  memset(out, 0, sizeof(float) * PURETD_FEATURES);

  // Both blocks index points in the on-roll player's numbering: my point p
  // and the opponent's checker standing on my point p both sit at (p-1)*4,
  // in their own block (encoding.py mirrors both blocks together).
  for (int pip = 1; pip <= 24; pip++) {
    int n = d.pips[pip];
    if (n == 0) continue;
    int p = (color == BG_BLACK) ? pip : 25 - pip;
    int block = (d.colors[pip] == color) ? 0 : 98;
    encode_checkers(out + block + (p - 1) * 4, n);
  }
  int my_bar = (color == BG_BLACK) ? d.pips[25] : d.pips[0];
  int opp_bar = (color == BG_BLACK) ? d.pips[0] : d.pips[25];
  int my_off = (color == BG_BLACK) ? d.black_off : d.white_off;
  int opp_off = (color == BG_BLACK) ? d.white_off : d.black_off;
  out[96] = (float)my_bar * 0.5f;
  out[97] = (float)my_off / 15.0f;
  out[194] = (float)opp_bar * 0.5f;
  out[195] = (float)opp_off / 15.0f;
}

EvalResult puretd_leaf (BoardState state, int color, void* ctx) {
  PuretdEval* ev = (PuretdEval*)ctx;
  EvalResult r;
  if (eval_terminal_position(state, (uint8_t)color, &r)) return r;
  if (ev->bearoff && bearoff_os_applies(state)) return bearoff_os_eval(ev->bearoff, state, color);

  float x[PURETD_FEATURES];
  float raw[NN_PROB5_OUTPUTS];
  float p[NN_PROB5_OUTPUTS];
  puretd_encode(state, color, x);

  // The scalar pass returns the five outputs under PureTD's four limits; the
  // SIMD pass returns them raw. The outcome rules give the same result for
  // both, because they apply the limits again after their own step.
  if (ev->simd) bgdb_nn_forward(ev->nn, x, PURETD_FEATURES, 1, raw);
  else nn_forward_prob5(&ev->model, x, raw);
  bgdb_outcome_rules(x, raw, p);
  ev->leaf_calls++;
  return eval_result_from_output(p);
}

// One block of m <= BGDB_NN_CHUNK encoded rows: the SIMD pass, then each
// row's outcome rules into out[rows[j]].
static void leaf_block (PuretdEval* ev, const int* rows, int m, EvalResult* out) {
  bgdb_nn_forward(ev->nn, ev->batch_x, PURETD_FEATURES, m, ev->batch_raw);
  for (int j = 0; j < m; j++) {
    float p[NN_PROB5_OUTPUTS];
    bgdb_outcome_rules(ev->batch_x + (size_t)j * PURETD_FEATURES, ev->batch_raw + (size_t)j * NN_PROB5_OUTPUTS, p);
    out[rows[j]] = eval_result_from_output(p);
  }
  ev->leaf_calls += (uint64_t)m;
}

void puretd_leaf_batch (const BoardState* states, int n, int color, void* ctx, EvalResult* out) {
  PuretdEval* ev = (PuretdEval*)ctx;
  if (!ev->simd) {
    for (int i = 0; i < n; i++) out[i] = puretd_leaf(states[i], color, ctx);
    return;
  }
  int rows[BGDB_NN_CHUNK];
  int m = 0;
  bool table = false, net = false;
  for (int i = 0; i < n; i++) {
    if (eval_terminal_position(states[i], (uint8_t)color, &out[i])) continue;
    if (ev->bearoff && bearoff_os_applies(states[i])) {
      out[i] = bearoff_os_eval(ev->bearoff, states[i], color);
      table = true;
      continue;
    }
    puretd_encode(states[i], color, ev->batch_x + (size_t)m * PURETD_FEATURES);
    rows[m++] = i;
    net = true;
    if (m == BGDB_NN_CHUNK) {
      leaf_block(ev, rows, m, out);
      m = 0;
    }
  }
  if (m) leaf_block(ev, rows, m, out);
  if (table && net) ev->mixed_batches++;
}
