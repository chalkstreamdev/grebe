/*
 * nn_simd.c - The batched SIMD forward pass (see nn_simd.h).
 *
 * Ported from PureTD's c_api/backend_simd.c at commit 18b0a80 (MIT, Alex
 * Strehl; LICENSES/puretd-MIT.txt). Kept: the panel packing of
 * bgc_backend_create, forward_chunk, the k-list builder, and the kernel body
 * with the generic pass's 4-lane macros. Dropped: the AVX-512 and AVX2
 * passes, BF16, the profile counters, the environment variables, and
 * forward_delta with its W0T, p0 and dv buffers.
 *
 * Kernels: outer-product register blocks. Per layer, W is packed into column
 * panels of PW = 16 output units: panel p holds W[p*16 .. p*16+15][k] for
 * k = 0..K-1, one 64-byte line per k (aligned, pad units zero). A
 * micro-kernel computes MR rows x NV vectors of VL = 4 units: per k it loads
 * NV weight vectors, broadcasts x[r][k] and does MR*NV multiply-adds into
 * register accumulators. The bias and the activation run in the epilogue on
 * whole vectors. No horizontal sums.
 *
 * Sparse k: a kernel walks a list of the k where some row of its tile is
 * nonzero instead of 0..K-1. Skipped terms are 0 * w, so the result does not
 * change. A list is used when it drops at least 1/8 of K.
 *
 * Rows run in chunks of CHUNK. A chunk is split into balanced tiles of at
 * most `tile` rows. Per layer the loop is vector group outer, tile inner, so
 * a weight group stays in cache across the tiles of the chunk.
 *
 * Exactness: every multiply and add is a separate IEEE operation (the
 * Makefile compiles this file with -ffp-contract=off), and a row's sums run
 * over k ascending in every tile shape, so a row's result is the same in any
 * batch or tile, and in the native and WASM builds. An accumulator starts at
 * +0 and never becomes -0, so the 0 * w terms a tile adds for another row's
 * nonzero k leave it unchanged.
 *
 * Under WASM SIMD, VMAX, VMIN and VNZMASK are written with intrinsics,
 * because clang may turn an element loop over a vector type into scalar
 * code. VBCAST builds the vector from four copies: the generic pass's
 * (v4sf){0} + s keeps an add in the inner loop, because +0 + -0 is +0. The
 * two forms differ only for s = -0, and no input or ReLU output is -0.
 */

#include "nn_simd.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __wasm_simd128__
#include <wasm_simd128.h>
#endif

#define CHUNK BGDB_NN_CHUNK
#define MRMAX BGDB_NN_TILE_MAX
#define VL 4                /* floats per vector */
#define NVMAX 4             /* widest vector group */
#define PW 16               /* packed panel width (floats): one cache line per k */
#define NVSLOTS 3           /* nv in {1, 2, 4} -> slot log2(nv) */
#define PFD 8               /* list kernels of <= PF_MR rows prefetch the weight rows PFD entries ahead */
#define PF_MR 2
#define PF_PAD 16           /* list tail pad >= PFD */

enum { ACT_RELU, ACT_LEAKY, ACT_HARDSIG, ACT_LINEAR };

typedef float v4sf __attribute__((vector_size(16)));

#define VEC v4sf
#define VZERO() ((v4sf){0})
#define VLOAD(p) (*(const v4sf *)(p))
#define VSTORE(p, v) (*(v4sf *)(p) = (v))
#define VBCAST(s) ((v4sf){(s), (s), (s), (s)})
#define VFMA(a, b, c) ((a) * (b) + (c))
#define VADD(a, b) ((a) + (b))
#define VMUL(a, b) ((a) * (b))
#define VDIV(a, b) ((a) / (b))

#ifdef __wasm_simd128__
/* pmax (b, a) is a > b ? a : b, and pmin (b, a) is a < b ? a : b, as the
 * element loops below. */
#define VMAX(a, b) ((v4sf)wasm_f32x4_pmax((v128_t)(b), (v128_t)(a)))
#define VMIN(a, b) ((v4sf)wasm_f32x4_pmin((v128_t)(b), (v128_t)(a)))
#define VNZMASK(p) ((unsigned)wasm_i32x4_bitmask(wasm_f32x4_ne(wasm_v128_load(p), wasm_f32x4_splat(0.0f))))
#elif defined(__SSE__)
/* x86-64: GCC compiles the element loops below to scalar maxss, minss and
 * comiss (found 2026-11-23 by objdump), so the native build ran the ReLU
 * clamp and the sparse k mask one lane at a time. maxps (a, b) is
 * a > b ? a : b and minps (a, b) is a < b ? a : b, as the loops; cmpneqps is
 * true for a NaN, as p[i] != 0.0f is. So the bits do not change. */
#include <xmmintrin.h>
#define VMAX(a, b) ((v4sf)_mm_max_ps((__m128)(a), (__m128)(b)))
#define VMIN(a, b) ((v4sf)_mm_min_ps((__m128)(a), (__m128)(b)))
#define VNZMASK(p) ((unsigned)_mm_movemask_ps(_mm_cmpneq_ps(_mm_loadu_ps(p), _mm_setzero_ps())))
#else
static inline v4sf v4_max (v4sf a, v4sf b) { v4sf r; for (int i = 0; i < 4; i++) r[i] = a[i] > b[i] ? a[i] : b[i]; return r; }
static inline v4sf v4_min (v4sf a, v4sf b) { v4sf r; for (int i = 0; i < 4; i++) r[i] = a[i] < b[i] ? a[i] : b[i]; return r; }
static inline unsigned v4_nzmask (const float* p) { unsigned m = 0; for (int i = 0; i < 4; i++) m |= (unsigned)(p[i] != 0.0f) << i; return m; }
#define VMAX(a, b) v4_max((a), (b))
#define VMIN(a, b) v4_min((a), (b))
#define VNZMASK(p) v4_nzmask(p)
#endif

#define SLOT(nv) ((nv) >= 4 ? 2 : (nv) >= 2 ? 1 : 0)

/* x rows (stride ldx) x NV vectors of W (panel stride ps floats) -> o rows
 * (stride ldo). kl/nk: k list, or kl == NULL for k = 0..K-1. */
typedef void (*kern_fn)(const float* x, int ldx, const float* W, size_t ps,
                        int K, const int* kl, int nk, const float* bias,
                        float* o, int ldo, int act);

typedef struct {
  int K, M, npan;     /* npan = ceil(M / PW) */
  float* W;           /* npan panels of K * PW */
  float* bias;        /* npan * PW, pad zero */
} layer;

struct bgdb_nn {
  int nl;             /* hidden + output */
  int activation, equity, out_dim;
  int sparse, mrmax;
  layer L[NN_MAX_LAYERS + 1];
  int ld;             /* scratch row stride (floats) */
  float* buf[2];      /* CHUNK x ld each */
  int* klist;         /* per tile: kstride ints */
  int kstride;
};

// ── Kernels ───────────────────────────────────────────────────────────

/* Offset of vector v of a group from the group's first vector. */
#define VOFF(v) ((size_t)((v) / (PW / VL)) * ps + (size_t)((v) % (PW / VL)) * VL)

static inline __attribute__((always_inline)) void
kbody (const int MR, const int NV, const int LIST, const float* x, int ldx,
       const float* W, size_t ps, int K, const int* kl, int nk,
       const float* bias, float* o, int ldo, int act) {
  VEC acc[MRMAX][NVMAX];
#pragma GCC unroll 4
  for (int r = 0; r < MR; r++)
#pragma GCC unroll 4
    for (int v = 0; v < NV; v++) acc[r][v] = VZERO();
  const int n = LIST ? nk : K;
#pragma GCC unroll 2
  for (int i = 0; i < n; i++) {
    const int k = LIST ? kl[i] : i;
    const float* w = W + (size_t)k * PW;
    if (LIST && MR <= PF_MR) {
      const float* wp = W + (size_t)kl[i + PFD] * PW;
#pragma GCC unroll 4
      for (int v = 0; v < NV; v += PW / VL) __builtin_prefetch(wp + VOFF(v), 0, 3);
    }
    VEC wv[NVMAX];
#pragma GCC unroll 4
    for (int v = 0; v < NV; v++) wv[v] = VLOAD(w + VOFF(v));
#pragma GCC unroll 4
    for (int r = 0; r < MR; r++) {
      const VEC xb = VBCAST(x[(size_t)r * ldx + k]);
#pragma GCC unroll 4
      for (int v = 0; v < NV; v++) acc[r][v] = VFMA(wv[v], xb, acc[r][v]);
    }
  }
  const VEC zero = VZERO();
#pragma GCC unroll 4
  for (int v = 0; v < NV; v++) {
    const VEC bv = VLOAD(bias + v * VL);
#pragma GCC unroll 4
    for (int r = 0; r < MR; r++) {
      VEC y = VADD(acc[r][v], bv);
      if (act == ACT_RELU) y = VMAX(y, zero);
      else if (act == ACT_LEAKY) y = VMAX(y, VMUL(y, VBCAST(0.01f)));
      else if (act == ACT_HARDSIG)
        y = VMIN(VMAX(VADD(VDIV(y, VBCAST(6.0f)), VBCAST(0.5f)), zero), VBCAST(1.0f));
      VSTORE(o + (size_t)r * ldo + v * VL, y);
    }
  }
}

#define KDEF(MR, NV) \
  static void k_##MR##_##NV (const float* x, int ldx, const float* W, size_t ps, int K, \
                             const int* kl, int nk, const float* bias, float* o, int ldo, int act) { \
    if (kl) kbody(MR, NV, 1, x, ldx, W, ps, K, kl, nk, bias, o, ldo, act); \
    else    kbody(MR, NV, 0, x, ldx, W, ps, K, kl, nk, bias, o, ldo, act); \
  }
#define INSTANTIATE KDEF(1,1) KDEF(1,2) KDEF(1,4) KDEF(2,1) KDEF(2,2) KDEF(2,4) \
  KDEF(3,1) KDEF(3,2) KDEF(4,1) KDEF(4,2)
INSTANTIATE
#undef KDEF

#define KDEF(MR, NV) [MR][SLOT(NV)] = k_##MR##_##NV,
static kern_fn const kern_tab[MRMAX + 1][NVSLOTS] = { INSTANTIATE };
#undef KDEF

/* The widest vector group built for each tile height. */
static const int nvmax_tab[MRMAX + 1] = {0, 4, 4, 2, 2};

/* The k < K where any of mr rows is nonzero, ascending. Returns the count. */
static int klist (const float* x, int ldx, int mr, int K, int* kl) {
  int c = 0, k0 = 0;
  for (; k0 + VL <= K; k0 += VL) {
    unsigned m = 0;
    for (int r = 0; r < mr; r++) m |= VNZMASK(x + (size_t)r * ldx + k0);
    while (m) {
      kl[c++] = k0 + __builtin_ctz(m);
      m &= m - 1;
    }
  }
  for (; k0 < K; k0++) {
    int nz = 0;
    for (int r = 0; r < mr; r++) nz |= (x[(size_t)r * ldx + k0] != 0.0f);
    if (nz) kl[c++] = k0;
  }
  for (int i = 0; i < PF_PAD; i++) kl[c + i] = c ? kl[c - 1] : 0;   /* prefetch pad */
  return c;
}

// ── Driver ────────────────────────────────────────────────────────────

static size_t round_up (size_t v, size_t m) { return (v + m - 1) / m * m; }

static void* alloc64 (size_t bytes) {
  bytes = round_up(bytes ? bytes : 64, 64);
  void* p = aligned_alloc(64, bytes);
  if (p) memset(p, 0, bytes);
  return p;
}

bgdb_nn* bgdb_nn_create (const NNModel* m) {
  bgdb_nn* b = (bgdb_nn*)calloc(1, sizeof(*b));
  if (!b) return NULL;
  b->sparse = 1;
  b->mrmax = MRMAX;
  b->nl = m->num_hidden + 1;
  b->activation = m->activation;
  b->equity = (m->output_mode == NN_OUTPUT_EQUITY);
  b->out_dim = m->layer_out[m->num_hidden];
  int kmax = 0, wmax = 0;
  for (int l = 0; l < b->nl; l++) {
    layer* y = &b->L[l];
    y->K = m->layer_in[l];
    y->M = m->layer_out[l];
    y->npan = (y->M + PW - 1) / PW;
    if (y->K > kmax) kmax = y->K;
    if (y->npan * PW > wmax) wmax = y->npan * PW;
    y->W = (float*)alloc64((size_t)y->npan * y->K * PW * sizeof(float));
    y->bias = (float*)alloc64((size_t)y->npan * PW * sizeof(float));
    if (!y->W || !y->bias) goto fail;
    for (int j = 0; j < y->M; j++) {
      float* dst = y->W + (size_t)(j / PW) * y->K * PW + j % PW;
      const float* src = m->weight[l] + (size_t)j * y->K;
      for (int k = 0; k < y->K; k++) dst[(size_t)k * PW] = src[k];
      y->bias[j] = m->bias[l][j];
    }
  }
  /* +16: breaks 4 KiB aliasing between the rows of a tile. */
  b->ld = (int)round_up((size_t)wmax, 16) + 16;
  b->kstride = kmax + PF_PAD + 16;
  for (int i = 0; i < 2; i++)
    if (!(b->buf[i] = (float*)alloc64((size_t)CHUNK * b->ld * sizeof(float)))) goto fail;
  if (!(b->klist = (int*)malloc((size_t)CHUNK * b->kstride * sizeof(int)))) goto fail;
  return b;
fail:
  fprintf(stderr, "nn_simd: out of memory\n");
  bgdb_nn_destroy(b);
  return NULL;
}

void bgdb_nn_destroy (bgdb_nn* b) {
  if (!b) return;
  for (int l = 0; l < NN_MAX_LAYERS + 1; l++) {
    free(b->L[l].W);
    free(b->L[l].bias);
  }
  free(b->buf[0]);
  free(b->buf[1]);
  free(b->klist);
  free(b);
}

void bgdb_nn_set (bgdb_nn* b, int sparse, int tile) {
  b->sparse = sparse;
  b->mrmax = tile;
}

static inline float sigmoidf_ (float v) { return 1.0f / (1.0f + expf(-v)); }

/* One chunk of n <= CHUNK rows. */
static void forward_chunk (bgdb_nn* b, const float* x, int ldx, int n, float* out) {
  const int nt = (n + b->mrmax - 1) / b->mrmax;
  int t0[CHUNK + 1];                          /* tile t = rows t0[t] .. t0[t+1]-1 */
  for (int t = 0; t <= nt; t++) t0[t] = (int)((long)t * n / nt);
  int nvg = NVMAX;                            /* vector group width: min over tiles */
  for (int t = 0; t < nt; t++) {
    int nv = nvmax_tab[t0[t + 1] - t0[t]];
    if (nv < nvg) nvg = nv;
  }
  int nk[CHUNK];
  const float* in = x;
  int ldi = ldx;
  for (int l = 0; l < b->nl; l++) {
    const layer* y = &b->L[l];
    const int hidden = (l < b->nl - 1);
    float* o = b->buf[l & 1];
    const int ldo = b->ld;
    int act = ACT_LINEAR;
    if (hidden) {
      switch (b->activation) {
        case NN_ACTIVATION_RELU: act = ACT_RELU; break;
        case NN_ACTIVATION_LEAKY_RELU: act = ACT_LEAKY; break;
        case NN_ACTIVATION_HARDSIGMOID: act = ACT_HARDSIG; break;
        case NN_ACTIVATION_SIGMOID: case NN_ACTIVATION_TANH: act = ACT_LINEAR; break;
        default: act = ACT_RELU;
      }
    }
    for (int t = 0; t < nt; t++) {
      const int mr = t0[t + 1] - t0[t];
      nk[t] = -1;
      if (b->sparse) {
        int c = klist(in + (size_t)t0[t] * ldi, ldi, mr, y->K, b->klist + (size_t)t * b->kstride);
        if (8 * c <= 7 * y->K) nk[t] = c;
      }
    }

    /* p counts vectors; a panel holds PW / VL of them. A group of nv > 1
       vectors starts on a multiple of nv, so on a panel boundary. */
    const size_t ps = (size_t)y->K * PW;
    const int nvec = y->npan * (PW / VL);
    for (int p = 0; p < nvec;) {
      const int nv = (p % nvg == 0 && p + nvg <= nvec) ? nvg : 1;
      const float* Wp = y->W + (size_t)(p / (PW / VL)) * ps + (size_t)(p % (PW / VL)) * VL;
      const int s = SLOT(nv);
      for (int t = 0; t < nt; t++) {
        const int r0 = t0[t], mr = t0[t + 1] - r0;
        const int* kl = nk[t] >= 0 ? b->klist + (size_t)t * b->kstride : NULL;
        kern_tab[mr][s](in + (size_t)r0 * ldi, ldi, Wp, ps, y->K,
                        kl, nk[t], y->bias + (size_t)p * VL,
                        o + (size_t)r0 * ldo + (size_t)p * VL, ldo, act);
      }
      p += nv;
    }
    if (hidden && (b->activation == NN_ACTIVATION_SIGMOID || b->activation == NN_ACTIVATION_TANH)) {
      const int sig = (b->activation == NN_ACTIVATION_SIGMOID);
      for (int r = 0; r < n; r++) {
        float* row = o + (size_t)r * ldo;
        for (int j = 0; j < y->M; j++) row[j] = sig ? sigmoidf_(row[j]) : tanhf(row[j]);
      }
    }
    in = o;
    ldi = ldo;
  }
  const int od = b->out_dim;
  for (int r = 0; r < n; r++) {
    const float* row = in + (size_t)r * ldi;
    for (int j = 0; j < od; j++) out[(size_t)r * od + j] = b->equity ? row[j] : sigmoidf_(row[j]);
  }
}

void bgdb_nn_forward (bgdb_nn* b, const float* x, int ldx, int n, float* out) {
  for (int r = 0; r < n; r += CHUNK) {
    const int c = (n - r < CHUNK) ? n - r : CHUNK;
    forward_chunk(b, x + (size_t)r * ldx, ldx, c, out + (size_t)r * b->out_dim);
  }
}
