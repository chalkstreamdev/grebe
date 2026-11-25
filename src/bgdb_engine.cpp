/*
 * bgdb_engine.cpp - The C ABI (see bgdb_engine.h).
 *
 * The on-roll player is always HedgeHog's BLACK, whose pip p is the on-roll
 * point p (BLACK moves 25 -> 0, bar on pip 25). The opponent is WHITE, and an
 * opponent checker on the on-roll player's point p also sits on pip p.
 *
 * Root plays are generated here, not by HedgeHog's explore_delta, because the
 * ABI returns each play's moves and explore_delta returns only successor
 * states. The generator is plain backgammon rules on two count arrays; the
 * native tests check that it yields the same successor set as explore_delta.
 * Inside the search, explore_delta does all move generation.
 */

#include "bgdb_engine.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "eval_puretd.h"
#include "bearoff_os.h"
#include "search_reduced.hpp"
#include "search_cube.hpp"
#include "bearoff_ts.hpp"
#include "cube/cube_decision.h"
#ifdef BGDB_LEAF_FOX
#include "eval_fox.h"
#endif

struct bgdb_engine {
  PuretdEval ev;
#ifdef BGDB_LEAF_FOX
  FoxEval fox;       /* the research build's leaf (eval_fox.h); bgdb_open_fox loads it */
  int open_mode;     /* HedgeHog's open search and cube code (bgdb_set_open) */
#endif
  BearoffTable bearoff;
  bool has_bearoff;
  int cube_method;   /* BGDB_CUBE_*, set by bgdb_set_options */
  int ts_on;         /* the two-sided bearoff table, set by bgdb_set_bearoff_ts */
  int checker_method;  /* BGDB_CHECKER_*, set by bgdb_set_checker_method */
  bgdb::BearoffTs* ts;  /* built on its first use */
};

// The cube methods this build implements.
static bool cube_method_built (int m) {
  return m == BGDB_CUBE_ROOT || m == BGDB_CUBE_HORIZON || m == BGDB_CUBE_FULL || m == BGDB_CUBE_LEAF;
}

// ── Positions ─────────────────────────────────────────────────────────

// Two count arrays in on-roll numbering: me[1..24] points, me[25] bar;
// opp[1..24] opponent checkers on my points, opp[25] the opponent's bar.
struct Board {
  int me[26];
  int opp[26];
};

static bool board_from_pos (const bgdb_pos* p, Board* b) {
  memset(b, 0, sizeof(*b));
  int nm = p->me_bar, no = p->opp_bar;
  for (int i = 1; i <= 24; i++) {
    if (p->me[i] && p->opp[i]) return false;
    b->me[i] = p->me[i];
    b->opp[i] = p->opp[i];
    nm += p->me[i];
    no += p->opp[i];
  }
  b->me[25] = p->me_bar;
  b->opp[25] = p->opp_bar;
  return nm <= 15 && no <= 15;
}

static BoardState board_state (const Board& b) {
  uint8_t black[15], white[15];
  int nb = 0, nw = 0;
  for (int i = 1; i <= 25; i++) {
    for (int k = 0; k < b.me[i]; k++) black[nb++] = (uint8_t)i;      // pip 25 = BLACK bar
    int pip = i == 25 ? 0 : i;                                        // pip 0 = WHITE bar
    for (int k = 0; k < b.opp[i]; k++) white[nw++] = (uint8_t)pip;
  }
  while (nb < 15) black[nb++] = 255;   // borne off
  while (nw < 15) white[nw++] = 255;
  return bg_set_state(white, black);
}

static void successor_string (const Board& b, char out[27]) {
  // XGID position field, on-roll player as bottom: slot 0 = top's bar,
  // slots 1..24 = points, slot 25 = bottom's bar. Uppercase = bottom.
  out[0] = b.opp[25] ? (char)('a' + b.opp[25] - 1) : '-';
  for (int i = 1; i <= 24; i++) {
    if (b.me[i]) out[i] = (char)('A' + b.me[i] - 1);
    else if (b.opp[i]) out[i] = (char)('a' + b.opp[i] - 1);
    else out[i] = '-';
  }
  out[25] = b.me[25] ? (char)('A' + b.me[25] - 1) : '-';
  out[26] = '\0';
}

// ── Root move generation ──────────────────────────────────────────────

struct GenPlay {
  Board board;
  int nmoves;
  int8_t moves[4][2];
  bool used_big;
};

static bool all_home (const Board& b) {
  for (int i = 7; i <= 25; i++) if (b.me[i]) return false;
  return true;
}

// One checker from `from` by `die`. Returns false when illegal.
static bool single_move (Board& b, int from, int die, int8_t mv[2]) {
  if (b.me[from] == 0) return false;
  if (b.me[25] && from != 25) return false;
  int to = from - die;
  if (to >= 1) {
    if (b.opp[to] >= 2) return false;
    b.me[from]--;
    if (b.opp[to] == 1) {
      b.opp[to] = 0;
      b.opp[25]++;
    }
    b.me[to]++;
  } else {
    if (!all_home(b)) return false;
    if (to < 0) {
      for (int i = from + 1; i <= 6; i++) if (b.me[i]) return false;
    }
    b.me[from]--;
    to = 0;
  }
  mv[0] = (int8_t)from;
  mv[1] = (int8_t)to;
  return true;
}

static void gen (const Board& b, const int* dice, int ndice, int depth, GenPlay& cur,
                 bool used_big_die, int big, std::vector<GenPlay>& out, int& max_used) {
  bool moved = false;
  if (depth < ndice) {
    for (int from = 25; from >= 1; from--) {
      Board nb = b;
      int8_t mv[2];
      if (!single_move(nb, from, dice[depth], mv)) continue;
      moved = true;
      cur.moves[depth][0] = mv[0];
      cur.moves[depth][1] = mv[1];
      gen(nb, dice, ndice, depth + 1, cur, used_big_die || dice[depth] == big, big, out, max_used);
    }
  }
  if (!moved && depth > 0) {
    if (depth > max_used) max_used = depth;
    GenPlay g = cur;
    g.board = b;
    g.nmoves = depth;
    g.used_big = used_big_die;
    out.push_back(g);
  }
}

static bool same_board (const Board& a, const Board& b) {
  return memcmp(&a, &b, sizeof(Board)) == 0;
}

static void legal_plays (const Board& b, int d1, int d2, std::vector<GenPlay>& out) {
  out.clear();
  std::vector<GenPlay> raw;
  int max_used = 0;
  GenPlay cur;
  memset(&cur, 0, sizeof(cur));
  int big = d1 > d2 ? d1 : d2;
  if (d1 == d2) {
    int dice[4] = {d1, d1, d1, d1};
    gen(b, dice, 4, 0, cur, false, big, raw, max_used);
  } else {
    int a[2] = {d1, d2}, c[2] = {d2, d1};
    gen(b, a, 2, 0, cur, false, big, raw, max_used);
    gen(b, c, 2, 0, cur, false, big, raw, max_used);
  }
  if (max_used == 0) return;
  bool need_big = false;
  if (d1 != d2 && max_used == 1) {
    for (const GenPlay& g : raw) if (g.nmoves == 1 && g.used_big) need_big = true;
  }
  for (const GenPlay& g : raw) {
    if (g.nmoves != max_used) continue;
    if (need_big && !g.used_big) continue;
    bool dup = false;
    for (const GenPlay& o : out) if (same_board(o.board, g.board)) { dup = true; break; }
    if (!dup) out.push_back(g);
  }
}

// ── Equity ────────────────────────────────────────────────────────────

struct Context {
  bool match;
  CubeMatchScore score;
  EquityMatchContext emc;
  CubeState cube;
  float x;
  int jacoby;
  bool dead_cube;
};

static Context context_for (const bgdb_pos* p) {
  Context c;
  memset(&c, 0, sizeof(c));
  c.match = p->me_away > 0 && p->opp_away > 0;
  c.x = p->cube_efficiency > 0.0f ? p->cube_efficiency : DEFAULT_CUBE_EFFICIENCY;
  c.cube.value = (uint8_t)(p->cube_value > 0 ? p->cube_value : 1);
  c.cube.owner = p->cube_owner == 0 ? CUBE_CENTERED
    : p->cube_owner > 0 ? CUBE_OWNED_BY_BLACK : CUBE_OWNED_BY_WHITE;
  c.jacoby = c.match ? 0 : p->jacoby;
  if (c.match) {
    c.score = cube_score_from_aways(p->me_away, p->opp_away);
    c.score.is_crawford = p->crawford ? 1 : 0;
    c.emc.my_away = p->me_away;
    c.emc.opp_away = p->opp_away;
    c.emc.cube_value = c.cube.value;
  }
  c.dead_cube = c.match && p->crawford;
  return c;
}

static bgdb::SearchParams search_params (bgdb_engine* e, const Context& c, int full_width) {
  bgdb::SearchParams sp;
#ifdef BGDB_LEAF_FOX
  sp.leaf = &fox_leaf;
  sp.batch = nullptr;
  sp.eval_ctx = &e->fox;
#else
  sp.leaf = &puretd_leaf;
  sp.batch = e->ev.batch ? &puretd_leaf_batch : nullptr;
  sp.eval_ctx = &e->ev;
#endif
  sp.root_color = BG_BLACK;
  sp.cube = c.dead_cube ? nullptr : &c.cube;
  sp.cube_efficiency = c.x;
  sp.match_ctx = c.match ? &c.emc : nullptr;
  sp.full_width = full_width;
  return sp;
}

static float cubeless_money (const EvalResult& r) {
  return (2.0f * r.win - 1.0f) + (r.gammon_win - r.gammon_loss) + (r.bg_win - r.bg_loss);
}

// The on-roll player's cubeful equity of a result in their POV (EMG at a
// score), on the corrected match take point (src/match_cube.hpp; Grebe
// completeness plan Task 2). Money play is HedgeHog's.
static float cubeful_value (const Context& c, const EvalResult& r) {
  const CubeMatchScore* score = c.match ? &c.score : nullptr;
  if (c.dead_cube) return match_emg_equity(&r, score, c.cube.value);
  CubeOwnership own = cube_ownership_for_player(&c.cube, BG_BLACK);
  return bgdb::match_cubeful_emg_fixed(&r, c.x, score, c.cube.value, own, c.jacoby);
}

// A play's figures: the five probabilities r and its cubeful value.
static void fill_play (bgdb_play& out, const GenPlay& g, const EvalResult& r, float cubeful, int ply) {
  out.nmoves = g.nmoves;
  memcpy(out.moves, g.moves, sizeof(out.moves));
  successor_string(g.board, out.successor);
  out.probs[0] = r.win;
  out.probs[1] = r.gammon_win;
  out.probs[2] = r.bg_win;
  out.probs[3] = r.gammon_loss;
  out.probs[4] = r.bg_loss;
  out.cubeless_equity = cubeless_money(r);
  out.cubeful_equity = cubeful;
  out.eval_ply = ply;
}

// A searched checker candidate under a checker method other than the root
// method (bgdb_set_checker_method; Grebe cubeful checker search plan,
// Decision 3). The candidate is the opponent's position before the roll.
// The cube search runs on it with bgdb::search's own parameters, tree and
// root color, and the opponent as the doubler (search_cube.hpp), so *probs
// is bgdb::search (sp, s, BG_WHITE, ply) bit for bit and only the value
// differs. HORIZON takes the opponent's no-double value; FOLD, FULL and LEAF
// take the opponent's own cube decision, F = max(ND, min(DT, DP)) where the
// opponent may double, else ND. Returns the mover's cubeful equity: -F in
// money, and 1 - F in match-winning chances as EMG at a match score, on the
// anchors cubeful_value uses. The caller keeps the root method for a dead
// cube (Decision 4a).
static float checker_value_searched (const bgdb::SearchParams& sp, const Context& c, BoardState s, int ply, int method,
                                     EvalResult* probs) {
  CubeMatchScore opp_score = cube_score_flip(&c.score);
  bgdb::CubeLeafCtx lc = bgdb::cube_leaf_ctx(c.cube, c.match ? &opp_score : nullptr, c.x, c.jacoby, BG_WHITE);
  lc.leaf_decision = method == BGDB_CHECKER_LEAF;
  bgdb::CubeNode node = method >= BGDB_CHECKER_FULL ? bgdb::search_full(sp, lc, s, ply)
                                                    : bgdb::search_horizon(sp, lc, s, BG_WHITE, ply);
  *probs = node.probs;

  float f = node.values.no_double;
  if (method != BGDB_CHECKER_HORIZON && lc.can_double) {
    // The opponent's double/pass is their cash of the cube as it stands.
    bgdb::CubeLevel as_is = {1, c.cube.owner};
    float pass = bgdb::level_cash(lc, as_is, BG_WHITE);
    float doubled = node.values.double_take < pass ? node.values.double_take : pass;
    if (doubled > f) f = doubled;
  }
  if (!c.match) return -f;
  float lo, hi;
  match_emg_anchors(&c.score, c.cube.value, &lo, &hi);
  return mwc_to_equity(1.0f - f, lo, hi);
}

// Every play at 0-ply, the opponent to roll at the leaf: what
// search (sp, play, BG_WHITE, 0) gives for each, in one batch when on.
static void prescan_plays (const bgdb::SearchParams& sp, const std::vector<GenPlay>& plays, std::vector<EvalResult>& out) {
  std::vector<BoardState> states(plays.size());
  for (size_t i = 0; i < plays.size(); i++) states[i] = board_state(plays[i].board);
  bgdb::eval_children_0ply(sp, states.data(), (int)states.size(), BG_WHITE, out.data());
}

// ── The two-sided bearoff table ──────────────────────────────────────

// The placement indices of a board in the table's class (each side at most
// BTS_N checkers, all on its home points, nobody on the bar), or false. The
// on-roll side's placement may be empty (0) after a play that bears off its
// last checker; the opponent's never is.
static bool ts_pair (const bgdb::BearoffTs& ts, const Board& b, bool mover_may_be_empty, int* a, int* opp) {
  int me[6], op[6], nme = 0;
  for (int i = 7; i <= 25; i++) if (b.me[i]) return false;
  if (b.opp[25]) return false;
  for (int i = 1; i <= 18; i++) if (b.opp[i]) return false;
  for (int p = 1; p <= 6; p++) {
    me[p - 1] = b.me[p];
    op[p - 1] = b.opp[25 - p];
    nme += b.me[p];
  }
  *opp = ts.index_of(op);
  if (*opp < 0) return false;
  if (nme == 0) {
    *a = 0;
    return mover_may_be_empty;
  }
  *a = ts.index_of(me);
  return *a >= 0;
}

// The table, when it is on and the board is in its class, built for the
// position's game; else null. *a and *opp are the board's placements. A
// position outside the class never builds a table.
static bgdb::BearoffTs* ts_ready (bgdb_engine* e, const bgdb_pos* p, const Context& c, const Board& b, int* a, int* opp) {
  if (!e->ts_on) return nullptr;
  if (!e->ts) e->ts = new bgdb::BearoffTs();
  if (!ts_pair(*e->ts, b, false, a, opp)) return nullptr;
  if (!e->ts->has_money()) e->ts->build_money();
  if (c.match) {
    const int crawford = p->crawford ? 1 : 0;
    const int pc = !crawford && (p->me_away == 1 || p->opp_away == 1) ? 1 : 0;
    if (!e->ts->has_match(p->me_away, p->opp_away, crawford, pc)) e->ts->build_match(p->me_away, p->opp_away, crawford, pc);
  }
  return e->ts;
}

// The on-roll player's cube state for the table.
static int ts_state (const Context& c) {
  if (c.cube.owner == CUBE_CENTERED) return bgdb::BTS_CENTERED;
  return cube_ownership_for_player(&c.cube, BG_BLACK) == EQUITY_WE_OWN_CUBE ? bgdb::BTS_MINE : bgdb::BTS_THEIRS;
}

// Every play's exact value from the table, best first, in place of the
// search. Every play gets the same ply, so the root split's parts all return
// this one list and its merge reproduces it (js/rootSplit.mjs).
static void ts_checker (const bgdb::BearoffTs& ts, const Context& c, int opp, const std::vector<GenPlay>& plays,
                        int ply, bgdb_checker_result* out) {
  const int state = ts_state(c);
  float lo = 0, hi = 0;
  if (c.match) match_emg_anchors(&c.score, c.cube.value, &lo, &hi);
  const int n = (int)plays.size();
  std::vector<bgdb_play> filled(n);
  for (int i = 0; i < n; i++) {
    int a2 = 0, o = 0;
    ts_pair(ts, plays[i].board, true, &a2, &o);
    const double win = a2 == 0 ? 1.0 : 1.0 - ts.money_win(opp, a2);
    const double v = c.match ? mwc_to_equity((float)ts.match_after_play(a2, opp, state, c.cube.value), lo, hi)
                             : ts.money_after_play(a2, opp, state);
    bgdb_play& pl = filled[i];
    pl.nmoves = plays[i].nmoves;
    memcpy(pl.moves, plays[i].moves, sizeof(pl.moves));
    successor_string(plays[i].board, pl.successor);
    pl.probs[0] = (float)win;
    pl.probs[1] = pl.probs[2] = pl.probs[3] = pl.probs[4] = 0.0f;
    pl.cubeless_equity = (float)(2.0 * win - 1.0);
    pl.cubeful_equity = (float)v;
    pl.eval_ply = ply;
  }
  std::stable_sort(filled.begin(), filled.end(), [] (const bgdb_play& x, const bgdb_play& z) { return x.cubeful_equity > z.cubeful_equity; });
  for (int i = 0; i < n; i++) out->plays[i] = filled[i];
  out->leaf_calls = 0;
}

// ── ABI ───────────────────────────────────────────────────────────────

#ifdef BGDB_LEAF_FOX
// ── The open mode: HedgeHog's open code as published ──────────────────
//
// Head-to-head plan, revision 2026-11-16. Every play is searched, with no
// prescan and no root filter, because search_community has neither. Its
// value is search_community's own choice key at the root. A dead cube makes
// the choices cubeless, as a NULL cube does in search_community.
static void checker_open (bgdb_engine* e, const Context& c, const std::vector<GenPlay>& plays, int ply,
                          bgdb_checker_result* out) {
  const CubeState* cube = c.dead_cube ? nullptr : &c.cube;
  const EquityMatchContext* mc = c.match ? &c.emc : nullptr;
  int n = (int)plays.size();
  std::vector<int> order(n);
  for (int i = 0; i < n; i++) {
    EvalResult r = fox_open_search(&e->fox, board_state(plays[i].board), BG_WHITE, ply, cube, c.x, mc);
    fill_play(out->plays[i], plays[i], r, fox_open_key(&r, cube, c.x, mc), ply);
    order[i] = i;
  }
  std::stable_sort(order.begin(), order.end(),
                   [&](int a, int z) { return out->plays[a].cubeful_equity > out->plays[z].cubeful_equity; });
  std::vector<bgdb_play> sorted(n);
  for (int k = 0; k < n; k++) sorted[k] = out->plays[order[k]];
  for (int k = 0; k < n; k++) out->plays[k] = sorted[k];
}

// The doubler's position before the roll, searched by search_community with
// the cube, then HedgeHog's own decision on the result: cube_evaluate_double
// in money, cube_evaluate_double_match (match winning chances) at a score,
// converted to equities on the anchors write_cube_values uses. The caller
// takes the verdict from the three equities, as for every other method.
static void cube_open (bgdb_engine* e, const Context& c, BoardState s, int ply, bgdb_cube_result* out) {
  EvalResult r = fox_open_search(&e->fox, s, BG_BLACK, ply, &c.cube, c.x, c.match ? &c.emc : nullptr);
  out->probs[0] = r.win;
  out->probs[1] = r.gammon_win;
  out->probs[2] = r.bg_win;
  out->probs[3] = r.gammon_loss;
  out->probs[4] = r.bg_loss;
  if (c.match) {
    CubeDecision d = cube_evaluate_double_match(&r, c.x, &c.cube, BG_BLACK, &c.score);
    float lo, hi;
    match_emg_anchors(&c.score, c.cube.value, &lo, &hi);
    out->no_double = mwc_to_equity(d.no_double_equity, lo, hi);
    out->double_take = mwc_to_equity(d.double_take_equity, lo, hi);
    out->double_pass = mwc_to_equity(d.double_pass_equity, lo, hi);
  } else {
    CubeDecision d = cube_evaluate_double(&r, c.x, &c.cube, BG_BLACK);
    out->no_double = d.no_double_equity;
    out->double_take = d.double_take_equity;
    out->double_pass = d.double_pass_equity;
  }
}
#endif

extern "C" {

bgdb_engine* bgdb_open (const uint8_t* weights, size_t len) {
  bgdb_engine* e = (bgdb_engine*)calloc(1, sizeof(bgdb_engine));
  if (!e) return nullptr;
  if (puretd_open(&e->ev, weights, len) != 0) {
    free(e);
    return nullptr;
  }
  e->cube_method = BGDB_CUBE_FULL;
  e->ts_on = 1;
  e->checker_method = BGDB_CHECKER_LEAF;
  return e;
}

void bgdb_close (bgdb_engine* e) {
  if (!e) return;
  delete e->ts;
#ifdef BGDB_LEAF_FOX
  fox_close(&e->fox);
#endif
  if (e->has_bearoff) bearoff_os_free(&e->bearoff);
  puretd_close(&e->ev);
  free(e);
}

#ifdef BGDB_LEAF_FOX
int bgdb_open_fox (bgdb_engine* e, const char* path) {
  return fox_open(&e->fox, &e->ev.bearoff, &e->ev.leaf_calls, path);
}

int bgdb_set_open (bgdb_engine* e, int on) {
  if (on != 0 && on != 1) return -1;
  e->open_mode = on;
  return 0;
}
#endif

int bgdb_set_bearoff (bgdb_engine* e, const uint8_t* table, size_t len) {
  if (e->has_bearoff) {
    bearoff_os_free(&e->bearoff);
    e->has_bearoff = false;
  }
  e->ev.bearoff = nullptr;
  if (!table) return 0;
  if (bearoff_os_load(&e->bearoff, table, len) != 0) return -1;
  e->has_bearoff = true;
  e->ev.bearoff = &e->bearoff;
  return 0;
}

int bgdb_set_bearoff_ts (bgdb_engine* e, int on) {
  if (on != 0 && on != 1) return -1;
  e->ts_on = on;
  return 0;
}

int bgdb_set_checker_method (bgdb_engine* e, int method) {
  if (method < BGDB_CHECKER_ROOT || method > BGDB_CHECKER_LEAF) return -1;
  e->checker_method = method;
  return 0;
}

int bgdb_set_options (bgdb_engine* e, int simd, int sparse, int batch, int tile, int cube) {
  if (!cube_method_built(cube)) return -1;
  if (puretd_set_options(&e->ev, simd, sparse, batch, tile) != 0) return -1;
  e->cube_method = cube;
  return 0;
}

int bgdb_eval_checker_part (bgdb_engine* e, const bgdb_pos* p, int d1, int d2,
                            int ply, int full_width, int rank_lo, int rank_hi,
                            bgdb_checker_result* out) {
  Board b;
  if (!board_from_pos(p, &b) || d1 < 1 || d1 > 6 || d2 < 1 || d2 > 6 || ply < 0) return -1;
  // The full recursion's cube levels: the leaf decision doubles them once more.
  if (e->checker_method == BGDB_CHECKER_FULL && ply > BGDB_FULL_MAX_PLY) return -1;
  if (e->checker_method == BGDB_CHECKER_LEAF && ply > BGDB_FULL_MAX_PLY - 1) return -1;
  uint64_t calls0 = e->ev.leaf_calls;
  Context c = context_for(p);
  bgdb::SearchParams sp = search_params(e, c, full_width);

  std::vector<GenPlay> plays;
  legal_plays(b, d1, d2, plays);
  int n = (int)plays.size();
  if (n > BGDB_MAX_PLAYS) return -2;
  out->nplays = n;

#ifdef BGDB_LEAF_FOX
  if (e->open_mode) {
    checker_open(e, c, plays, ply, out);
    out->leaf_calls = e->ev.leaf_calls - calls0;
    return 0;
  }
#endif

  // A position in the two-sided table's class: every play from exact values.
  int ta = 0, to = 0;
  if (const bgdb::BearoffTs* ts = ts_ready(e, p, c, b, &ta, &to)) {
    ts_checker(*ts, c, to, plays, ply, out);
    return 0;
  }

  // 0-ply prescan of every play: the opponent to roll at the leaf.
  std::vector<EvalResult> prescan(n);
  prescan_plays(sp, plays, prescan);
  std::vector<int> order(n);
  for (int i = 0; i < n; i++) {
    fill_play(out->plays[i], plays[i], prescan[i], cubeful_value(c, prescan[i]), 0);
    order[i] = i;
  }
  auto by_equity = [&](int a, int z) { return out->plays[a].cubeful_equity > out->plays[z].cubeful_equity; };
  std::stable_sort(order.begin(), order.end(), by_equity);

  // This part's ranks, searched deeper. bgdb_eval_checker asks for the root
  // filter; a caller may ask for a rank past it, to search one play the
  // filter cut (the played play, local engine integration plan Decision 5).
  // The checker method values each searched play; a dead cube keeps the
  // root method.
  if (ply >= 1) {
    const bool root_method = e->checker_method == BGDB_CHECKER_ROOT || c.dead_cube;
    int lo = rank_lo > 0 ? rank_lo : 0;
    int hi = rank_hi < n ? rank_hi : n;
    for (int k = lo; k < hi; k++) {
      int i = order[k];
      BoardState s = board_state(plays[i].board);
      EvalResult r;
      float value;
      if (root_method) {
        r = bgdb::search(sp, s, BG_WHITE, ply);
        value = cubeful_value(c, r);
      } else {
        value = checker_value_searched(sp, c, s, ply, e->checker_method, &r);
      }
      fill_play(out->plays[i], plays[i], r, value, ply);
    }
  }

  std::vector<bgdb_play> sorted(n);
  for (int k = 0; k < n; k++) sorted[k] = out->plays[order[k]];
  for (int k = 0; k < n; k++) out->plays[k] = sorted[k];
  out->leaf_calls = e->ev.leaf_calls - calls0;
  return 0;
}

int bgdb_eval_checker (bgdb_engine* e, const bgdb_pos* p, int d1, int d2,
                       int ply, int full_width, bgdb_checker_result* out) {
  int rc = bgdb_eval_checker_part(e, p, d1, d2, ply, full_width, 0, BGDB_ROOT_FILTER, out);
  if (rc != 0 || ply < 1) return rc;

  // The searched plays, re-ranked by their deeper equity; ties keep prescan order.
  int keep = out->nplays < BGDB_ROOT_FILTER ? out->nplays : BGDB_ROOT_FILTER;
  std::stable_sort(out->plays, out->plays + keep,
                   [](const bgdb_play& a, const bgdb_play& z) { return a.cubeful_equity > z.cubeful_equity; });
  return 0;
}

// The three equities from a root node's probabilities and values. Double/
// pass is the cash, as at the root.
static void write_cube_values (const Context& c, const bgdb::CubeNode& root, bgdb_cube_result* out);

// The root method: the five probabilities searched with the cube left out,
// then Janowski's formula once on their average, through search_cube.hpp's
// leaf values. The position is before the roll, the doubler on roll.
static void eval_cube_root (const bgdb::SearchParams& sp, const Context& c, BoardState s, int ply,
                            bgdb_cube_result* out) {
  bgdb::CubeLeafCtx lc = bgdb::cube_leaf_ctx(c.cube, c.match ? &c.score : nullptr, c.x, c.jacoby, BG_BLACK);
  bgdb::CubeNode root;
  root.probs = bgdb::search(sp, s, BG_BLACK, ply);
  root.values = bgdb::leaf_values(lc, root.probs);
  write_cube_values(c, root, out);
}

// Stage 1, the horizon, and stage 2, the full recursion (search_cube.hpp).
// Both value the leaves with Janowski's formula and average up the tree;
// the full recursion also takes the cube decisions below the root.
static void eval_cube_searched (const bgdb::SearchParams& sp, const Context& c, BoardState s, int ply, bool full,
                                bool leaf_decision, bgdb_cube_result* out) {
  bgdb::CubeLeafCtx lc = bgdb::cube_leaf_ctx(c.cube, c.match ? &c.score : nullptr, c.x, c.jacoby, BG_BLACK);
  lc.leaf_decision = leaf_decision;
  bgdb::CubeNode root = full ? bgdb::search_full(sp, lc, s, ply) : bgdb::search_horizon(sp, lc, s, BG_BLACK, ply);
  write_cube_values(c, root, out);
}

static void write_cube_values (const Context& c, const bgdb::CubeNode& root, bgdb_cube_result* out) {
  out->probs[0] = root.probs.win;
  out->probs[1] = root.probs.gammon_win;
  out->probs[2] = root.probs.bg_win;
  out->probs[3] = root.probs.gammon_loss;
  out->probs[4] = root.probs.bg_loss;
  if (c.match) {
    int my_away = c.score.match_length - c.score.my_score;
    int opp_away = c.score.match_length - c.score.opp_score;
    float pass = met_after_points_ex(my_away, opp_away, c.cube.value, c.score.post_crawford ? 1 : 0);
    float lo, hi;
    match_emg_anchors(&c.score, c.cube.value, &lo, &hi);
    out->no_double = mwc_to_equity(root.values.no_double, lo, hi);
    out->double_take = mwc_to_equity(root.values.double_take, lo, hi);
    out->double_pass = mwc_to_equity(pass, lo, hi);
  } else {
    out->no_double = root.values.no_double;
    out->double_take = root.values.double_take;
    out->double_pass = 1.0f;
  }
}

int bgdb_eval_cube (bgdb_engine* e, const bgdb_pos* p, int ply, int full_width,
                    bgdb_cube_result* out) {
  Board b;
  if (!board_from_pos(p, &b) || ply < 0) return -1;
  Context c = context_for(p);
  if (c.dead_cube || c.cube.owner == CUBE_OWNED_BY_WHITE) return -3;
  uint64_t calls0 = e->ev.leaf_calls;
  bgdb::SearchParams sp = search_params(e, c, full_width);

  // A position in the two-sided table's class: the exact values, no search.
  // The open mode uses no table.
  int ta = 0, to = 0;
#ifdef BGDB_LEAF_FOX
  const bgdb::BearoffTs* ts = e->open_mode ? nullptr : ts_ready(e, p, c, b, &ta, &to);
#else
  const bgdb::BearoffTs* ts = ts_ready(e, p, c, b, &ta, &to);
#endif
  bgdb::BtsCube tc;
  if (ts && (!c.match || ts->match_cube(ta, to, ts_state(c), c.cube.value, &tc))) {
    if (!c.match) tc = ts->money_cube(ta, to, ts_state(c));
    float lo = 0, hi = 0;
    if (c.match) match_emg_anchors(&c.score, c.cube.value, &lo, &hi);
    auto emg = [&] (double v) { return c.match ? mwc_to_equity((float)v, lo, hi) : (float)v; };
    out->probs[0] = (float)ts->money_win(ta, to);
    out->probs[1] = out->probs[2] = out->probs[3] = out->probs[4] = 0.0f;
    out->no_double = emg(tc.no_double);
    out->double_take = emg(tc.double_take);
    out->double_pass = c.match ? emg(tc.double_pass) : 1.0f;
#ifdef BGDB_LEAF_FOX
  } else if (e->open_mode) {
    cube_open(e, c, board_state(b), ply, out);
#endif
  } else {
  switch (e->cube_method) {
    case BGDB_CUBE_ROOT: eval_cube_root(sp, c, board_state(b), ply, out); break;
    case BGDB_CUBE_HORIZON: eval_cube_searched(sp, c, board_state(b), ply, false, false, out); break;
    case BGDB_CUBE_FULL:
    case BGDB_CUBE_LEAF:
      if (ply > BGDB_FULL_MAX_PLY) return -1;
      eval_cube_searched(sp, c, board_state(b), ply, true, e->cube_method == BGDB_CUBE_LEAF, out);
      break;
    default: return -1;
  }
  }

  // The verdict from the three equities, exactly as worker.py derives it.
  bool opp_would_take = out->double_take <= out->double_pass;
  float eq_if_double = opp_would_take ? out->double_take : out->double_pass;
  const char* v;
  if (eq_if_double > out->no_double) v = opp_would_take ? "double-take" : "double-pass";
  else if (out->double_take > out->no_double) v = "too-good";
  else v = "no-double";
  strncpy(out->verdict, v, BGDB_VERDICT_LEN - 1);
  out->verdict[BGDB_VERDICT_LEN - 1] = '\0';
  out->leaf_calls = e->ev.leaf_calls - calls0;
  return 0;
}

int bgdb_best_play_0ply (bgdb_engine* e, const bgdb_pos* p, int d1, int d2,
                         bgdb_checker_result* out) {
  Board b;
  if (!board_from_pos(p, &b)) return -1;
  Context c = context_for(p);
  bgdb::SearchParams sp = search_params(e, c, 0);
  std::vector<GenPlay> plays;
  legal_plays(b, d1, d2, plays);
  out->nplays = 0;
  if (plays.empty()) return -1;
  std::vector<EvalResult> prescan(plays.size());
  prescan_plays(sp, plays, prescan);
  int best = -1;
  float best_eq = 0.0f;
  bgdb_play tmp;
  for (size_t i = 0; i < plays.size(); i++) {
    fill_play(tmp, plays[i], prescan[i], cubeful_value(c, prescan[i]), 0);
    if (best < 0 || tmp.cubeful_equity > best_eq) {
      best = (int)i;
      best_eq = tmp.cubeful_equity;
      out->plays[0] = tmp;
    }
  }
  out->nplays = 1;
  return 0;
}

void bgdb_eval_0ply (bgdb_engine* e, const bgdb_pos* p, float probs[5]) {
  Board b;
  board_from_pos(p, &b);
#ifdef BGDB_LEAF_FOX
  EvalResult r = fox_leaf(board_state(b), BG_BLACK, &e->fox);
#else
  EvalResult r = puretd_leaf(board_state(b), BG_BLACK, &e->ev);
#endif
  probs[0] = r.win;
  probs[1] = r.gammon_win;
  probs[2] = r.bg_win;
  probs[3] = r.gammon_loss;
  probs[4] = r.bg_loss;
}

// For the native tests: the successor count explore_delta gives the same roll.
int bgdb_debug_explore_count (const bgdb_pos* p, int d1, int d2) {
  Board b;
  if (!board_from_pos(p, &b)) return -1;
  BoardState* succ = (BoardState*)malloc(sizeof(BoardState) * MAX_SUCCESSOR_STATES);
  BoardState s = board_state(b);
  int n = explore_delta(s, BG_BLACK, (uint8_t)d1, (uint8_t)d2, succ);
  // explore_delta answers a dance with the unchanged board as its one successor.
  if (n == 1 && memcmp(&succ[0], &s, sizeof(BoardState)) == 0) n = 0;
  free(succ);
  return n;
}

// For the native tests: batch calls that held both table rows and net rows.
uint64_t bgdb_debug_mixed_batches (bgdb_engine* e) {
  return e->ev.mixed_batches;
}

int bgdb_debug_legal_count (const bgdb_pos* p, int d1, int d2) {
  Board b;
  if (!board_from_pos(p, &b)) return -1;
  std::vector<GenPlay> plays;
  legal_plays(b, d1, d2, plays);
  return (int)plays.size();
}

}  // extern "C"
