// bearoff_ts.hpp
//
// The two-sided bearoff table: exact cubeful values for every short bear-off,
// by our own recursion (Grebe completeness plan Task 5). No gnubg code or
// data is used; the move rules are the game's, and the match equity table is
// ours (met_kazaross_xg2.h).
//
// The class. Each side has at most BTS_N = 6 checkers left, all on its six
// home points, and nobody is on the bar. A side with six checkers or fewer
// has borne off nine or more, so no gammon is possible: every game ends in a
// single win, and the Jacoby rule changes nothing. 924 placements a side,
// the empty one included, give 923 x 923 = 851,929 positions in play.
//
// Money. The values are in units of the cube on the table, for the player
// on roll before the roll, with perfect checker and cube play by both sides
// and no beavers. State C: the cube is centered; M: the player on roll owns
// it; O: the opponent owns it.
//   ND[s](a, b) = 1/36 * sum over rolls of w * max over plays a' of
//                 ( +1 if a' is empty, else -V[flip s](b, a') ),
//                 flip C = C, flip M = O, flip O = M;
//   V[O] = ND[O];  V[s] = max(ND[s], min(2 * ND[O], 1)) for s in {C, M}.
// A cube decision's equities are no double ND[s], double/take 2 * ND[O],
// double/pass +1.
//
// Match play. The values are match-winning chances (MWC) at one score: x
// points to go for the player on roll, y for the opponent, cube value v. A
// single win of v points is worth met_after_points_ex(x, y, v, pc), where pc
// marks that the next game is post-Crawford (the current game is the
// Crawford game or later).
//   ND[s](a, b | x, y, v) = 1/36 * sum of w * max over a' of
//                           ( win(x, y, v) if a' is empty,
//                             else 1 - V[flip s](b, a' | y, x, v) );
//   V[s] = max(ND[s], min(V[O](a, b | x, y, 2v), win(x, y, v))) for s in
//          {C, M}; V[O] = ND[O].
// No double in the Crawford game, and none at the top cube value (the first
// power of two that is at least both aways), where a bigger cube changes
// nothing. The tables for (x, y) and (y, x) fill together, cube values from
// the top down, so V[O] at 2v is ready when v needs it.
//
// The plays. In a bear-off every die can be played: a checker on point p
// moves to p - d when p > d, bears off when p == d, and bears off from below
// d only from the highest occupied point. So a roll always uses both dice
// (four on a double) unless the first ones bear the last checker off.
//
// Memory (Task 5 Step 4). A pair's successors (b, a') always hold fewer pips
// than (a, b), so the table fills by total pips, walked through the index
// ranges of each pip count (the placements are sorted by pips). A centered
// cube exists only at cube value 1, and a cube at value 1 is always
// centered, so value 1 keeps one state (centered) and a higher value two
// (owned, opponent owns); the Crawford game is value 1 with no double. Finished values are stored as
// uint16: money on [-1, 1], MWC and win chances on [0, 1], steps of 3.1e-5
// and 1.5e-5. Only the cube value being filled is held in float. A query's
// own no-double value is recomputed from its 21 rolls, so ND is never
// stored.

#ifndef BGDB_BEAROFF_TS_HPP
#define BGDB_BEAROFF_TS_HPP

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

#include "met_kazaross_xg2.h"

namespace bgdb {

constexpr int BTS_N = 6;
constexpr int BTS_MAX_PIPS = 6 * BTS_N;

enum BtsState { BTS_CENTERED = 0, BTS_MINE = 1, BTS_THEIRS = 2 };

// A cube decision from the table: the three values, money equity or MWC.
struct BtsCube {
  double no_double, double_take, double_pass;
};

class BearoffTs {
 public:
  // The placements, their plays and the pip ranges. Cheap; done once.
  BearoffTs () {
    std::array<int, 7> c{};
    enumerate(c, 6, BTS_N);
    std::sort(placements_.begin(), placements_.end(), [] (const auto& x, const auto& y) {
      int px = pips(x), py = pips(y);
      return px != py ? px < py : key(x) < key(y);
    });
    index_of_key_.assign(7 * 7 * 7 * 7 * 7 * 7, -1);
    for (size_t i = 0; i < placements_.size(); i++) index_of_key_[key(placements_[i])] = (int)i;
    m_ = (int)placements_.size() - 1;
    pip_start_.assign(BTS_MAX_PIPS + 2, (int)placements_.size());
    for (int i = (int)placements_.size() - 1; i >= 0; i--) pip_start_[pips(placements_[i])] = i;
    for (int p = BTS_MAX_PIPS; p >= 0; p--) pip_start_[p] = std::min(pip_start_[p], pip_start_[p + 1]);

    int r = 0;
    for (int d1 = 1; d1 <= 6; d1++) {
      for (int d2 = d1; d2 <= 6; d2++) {
        d1_[r] = d1;
        d2_[r] = d2;
        weight_[r] = d1 == d2 ? 1 : 2;
        r++;
      }
    }
    move_start_.assign((size_t)placements_.size() * 21 + 1, 0);
    for (size_t i = 0; i < placements_.size(); i++) {
      for (int k = 0; k < 21; k++) {
        move_start_[i * 21 + k] = (int)moves_.size();
        if (i > 0) for (int to : plays(placements_[i], d1_[k], d2_[k])) moves_.push_back(to);
      }
    }
    move_start_.back() = (int)moves_.size();
  }

  // The placement index of counts on points 1..6, or -1 outside the class
  // (none, or more than BTS_N checkers).
  int index_of (const int counts[6]) const {
    int total = 0;
    std::array<int, 7> c{};
    for (int p = 1; p <= 6; p++) {
      if (counts[p - 1] < 0) return -1;
      c[p] = counts[p - 1];
      total += c[p];
    }
    if (total == 0 || total > BTS_N) return -1;
    return index_of_key_[key(c)];
  }

  // ── Money ──────────────────────────────────────────────────────────────

  bool has_money () const { return !money_.vo.empty(); }

  void build_money () {
    const size_t cells = (size_t)m_ * m_;
    std::vector<float> P(cells), VC(cells), VM(cells), VO(cells);
    for_each_pair([&] (int a, int b) {
      double p = 0, c = 0, mo = 0, o = 0;
      for (int k = 0; k < 21; k++) {
        double bp = -1, bc = -9, bm = -9, bo = -9;
        for (int t = move_start_[a * 21 + k]; t < move_start_[a * 21 + k + 1]; t++) {
          int a2 = moves_[t];
          if (a2 == 0) {
            bp = bc = bm = bo = 1;
            break;
          }
          size_t j = at(b, a2);
          bp = std::max(bp, 1.0 - P[j]);
          bc = std::max(bc, -(double)VC[j]);
          bm = std::max(bm, -(double)VO[j]);
          bo = std::max(bo, -(double)VM[j]);
        }
        p += weight_[k] * bp;
        c += weight_[k] * bc;
        mo += weight_[k] * bm;
        o += weight_[k] * bo;
      }
      size_t i = at(a, b);
      P[i] = (float)(p / 36);
      const double ndo = o / 36, doubled = std::min(2.0 * ndo, 1.0);
      VC[i] = (float)std::max(c / 36, doubled);
      VM[i] = (float)std::max(mo / 36, doubled);
      VO[i] = (float)ndo;
    });
    money_.p = quantize(P, 0, 1);
    money_.vc = quantize(VC, -1, 1);
    money_.vm = quantize(VM, -1, 1);
    money_.vo = quantize(VO, -1, 1);
  }

  // The money cube decision of the player on roll; state is C or M.
  BtsCube money_cube (int a, int b, int state) const {
    double nd = money_nd(a, b, state), ndo = money_nd(a, b, BTS_THEIRS);
    return {nd, 2.0 * ndo, 1.0};
  }

  // The cubeless win chance of the player on roll (money table).
  double money_win (int a, int b) const { return decode(money_.p[at(a, b)], 0, 1); }

  // The mover's money equity after a play that leaves a2 against b, the
  // opponent to roll; state is the mover's cube state.
  double money_after_play (int a2, int b, int state) const {
    if (a2 == 0) return 1.0;
    size_t j = at(b, a2);
    return -decode(money_side_value(state, j), -1, 1);
  }

  // ── Match play ─────────────────────────────────────────────────────────

  bool has_match (int x, int y, int crawford, int pc) const {
    return match_.built && match_.x == x && match_.y == y && match_.crawford == crawford && match_.pc == pc;
  }

  void build_match (int x, int y, int crawford, int pc) {
    match_ = Match{};
    match_.x = x;
    match_.y = y;
    match_.crawford = crawford;
    match_.pc = pc;
    int top = 1;
    while (top < x || top < y) top *= 2;
    match_.top = crawford ? 1 : top;
    const int pc_after = crawford || pc ? 1 : 0;
    const size_t cells = (size_t)m_ * m_;

    for (int v = match_.top; v >= 1; v /= 2) {
      const bool can_double = !crawford && v < match_.top;
      const bool centered = v == 1;
      std::vector<float> fc[2], fm[2], fo[2];
      for (int s = 0; s < 2; s++) {
        if (centered) {
          fc[s].assign(cells, 0.0f);
        } else {
          fm[s].assign(cells, 0.0f);
          fo[s].assign(cells, 0.0f);
        }
      }
      const float win[2] = {met_after_points_ex(x, y, v, pc_after), met_after_points_ex(y, x, v, pc_after)};
      const Level* doubled[2] = {can_double ? &match_.mine[log2(2 * v)] : nullptr,
                                 can_double ? &match_.theirs[log2(2 * v)] : nullptr};

      for_each_pair([&] (int a, int b) {
        for (int s = 0; s < 2; s++) {
          const int o = 1 - s;
          double c = 0, mo = 0, ow = 0;
          for (int k = 0; k < 21; k++) {
            double bc = -9, bm = -9, bo = -9;
            for (int t = move_start_[a * 21 + k]; t < move_start_[a * 21 + k + 1]; t++) {
              int a2 = moves_[t];
              if (a2 == 0) {
                bc = bm = bo = win[s];
                break;
              }
              size_t j = at(b, a2);
              if (centered) {
                bc = std::max(bc, 1.0 - fc[o][j]);
              } else {
                bm = std::max(bm, 1.0 - fo[o][j]);   // the mover owns: the opponent sees O
                bo = std::max(bo, 1.0 - fm[o][j]);   // the opponent owns: they see M
              }
            }
            c += weight_[k] * bc;
            mo += weight_[k] * bm;
            ow += weight_[k] * bo;
          }
          size_t i = at(a, b);
          const double cap = can_double ? std::min(decode(doubled[s]->vo[i], 0, 1), (double)win[s]) : 0;
          if (centered) {
            fc[s][i] = (float)(can_double ? std::max(c / 36, cap) : c / 36);
          } else {
            fm[s][i] = (float)(can_double ? std::max(mo / 36, cap) : mo / 36);
            fo[s][i] = (float)(ow / 36);
          }
        }
      });
      for (int s = 0; s < 2; s++) {
        Level& lv = s == 0 ? match_.mine[log2(v)] : match_.theirs[log2(v)];
        if (centered) {
          lv.vc = quantize(fc[s], 0, 1);
        } else {
          lv.vm = quantize(fm[s], 0, 1);
          lv.vo = quantize(fo[s], 0, 1);
        }
      }
    }
    match_.built = true;
  }

  // The match cube decision of the player on roll at the built score, at
  // cube value v; state is C (value 1) or M (above 1). False when v is past
  // the top value, or the state does not exist at v.
  bool match_cube (int a, int b, int state, int v, BtsCube* out) const {
    if (v < 1 || v > match_.top || (v == 1) != (state == BTS_CENTERED)) return false;
    const int pc_after = match_.crawford || match_.pc ? 1 : 0;
    const double win = met_after_points_ex(match_.x, match_.y, v, pc_after);
    const double nd = match_nd(a, b, state, v, win);
    const bool live = !match_.crawford && v < match_.top;
    const double take = live ? decode(match_.mine[log2(2 * v)].vo[at(a, b)], 0, 1) : nd;
    *out = {nd, take, win};
    return true;
  }

  // The mover's MWC after a play that leaves a2 against b, the opponent to
  // roll, at cube value v; state is the mover's cube state (C at value 1).
  double match_after_play (int a2, int b, int state, int v) const {
    const int pc_after = match_.crawford || match_.pc ? 1 : 0;
    if (a2 == 0) return met_after_points_ex(match_.x, match_.y, v, pc_after);
    const Level& op = match_.theirs[log2(v)];
    const size_t j = at(b, a2);
    const uint16_t q = v == 1 ? op.vc[j] : state == BTS_MINE ? op.vo[j] : op.vm[j];
    return 1.0 - decode(q, 0, 1);
  }

  // Bytes held by the stored tables, for the memory measure.
  size_t bytes () const {
    size_t n = money_.p.size() + money_.vc.size() + money_.vm.size() + money_.vo.size();
    for (const auto* side : {&match_.mine, &match_.theirs}) {
      for (const Level& lv : *side) n += lv.vc.size() + lv.vm.size() + lv.vo.size();
    }
    return n * sizeof(uint16_t);
  }

 private:
  struct Money {
    std::vector<uint16_t> p, vc, vm, vo;
  };
  struct Level {
    std::vector<uint16_t> vc, vm, vo;   // vc at cube value 1 (the Crawford game too); vm and vo above
  };
  struct Match {
    bool built = false;
    int x = 0, y = 0, crawford = 0, pc = 0, top = 1;
    std::array<Level, 8> mine, theirs;  // by log2 of the cube value: (x, y) and (y, x)
  };

  std::vector<std::array<int, 7>> placements_;
  std::vector<int> index_of_key_, pip_start_, move_start_, moves_;
  std::array<int, 21> d1_{}, d2_{}, weight_{};
  int m_ = 0;
  Money money_;
  Match match_;

  static int pips (const std::array<int, 7>& c) {
    int s = 0;
    for (int p = 1; p <= 6; p++) s += p * c[p];
    return s;
  }
  static int key (const std::array<int, 7>& c) {
    int k = 0;
    for (int p = 6; p >= 1; p--) k = k * 7 + c[p];
    return k;
  }
  static int log2 (int v) {
    int l = 0;
    while (v > 1) {
      v /= 2;
      l++;
    }
    return l;
  }
  size_t at (int a, int b) const { return (size_t)(a - 1) * m_ + (b - 1); }

  static std::vector<uint16_t> quantize (const std::vector<float>& f, double lo, double hi) {
    std::vector<uint16_t> q(f.size());
    for (size_t i = 0; i < f.size(); i++) {
      double u = (f[i] - lo) / (hi - lo);
      q[i] = (uint16_t)std::lround(std::min(1.0, std::max(0.0, u)) * 65535.0);
    }
    return q;
  }
  static double decode (uint16_t q, double lo, double hi) { return lo + (hi - lo) * (q / 65535.0); }

  void enumerate (std::array<int, 7>& c, int point, int left) {
    if (point == 0) {
      placements_.push_back(c);
      return;
    }
    for (int n = 0; n <= left; n++) {
      c[point] = n;
      enumerate(c, point - 1, left - n);
    }
    c[point] = 0;
  }

  // Every distinct placement a roll leads to, as placement indices.
  std::vector<int> plays (const std::array<int, 7>& c, int d1, int d2) const {
    std::vector<int> dice = d1 == d2 ? std::vector<int>{d1, d1, d1, d1} : std::vector<int>{d1, d2};
    std::vector<std::vector<int>> orders = {dice};
    if (d1 != d2) orders.push_back({d2, d1});
    std::vector<int> result;
    for (const auto& order : orders) {
      std::vector<std::array<int, 7>> frontier = {c};
      for (int d : order) {
        std::vector<std::array<int, 7>> next;
        for (const auto& f : frontier) play_die(f, d, next);
        frontier.swap(next);
      }
      for (const auto& f : frontier) result.push_back(index_of_key_[key(f)]);
    }
    std::sort(result.begin(), result.end());
    result.erase(std::unique(result.begin(), result.end()), result.end());
    return result;
  }

  static void play_die (const std::array<int, 7>& c, int d, std::vector<std::array<int, 7>>& out) {
    int high = 0;
    for (int p = 6; p >= 1; p--) {
      if (c[p] > 0) {
        high = p;
        break;
      }
    }
    if (high == 0) {
      out.push_back(c);
      return;
    }
    for (int p = 1; p <= 6; p++) {
      if (c[p] == 0) continue;
      if (p > d || p == d || p == high) {
        auto n = c;
        n[p]--;
        if (p > d) n[p - d]++;
        out.push_back(n);
      }
    }
  }

  // Every pair in order of total pips, through the pip ranges.
  template <typename F>
  void for_each_pair (F&& f) const {
    for (int total = 2; total <= 2 * BTS_MAX_PIPS; total++) {
      for (int pa = 1; pa <= BTS_MAX_PIPS && pa < total; pa++) {
        int pb = total - pa;
        if (pb < 1 || pb > BTS_MAX_PIPS) continue;
        for (int a = pip_start_[pa]; a < pip_start_[pa + 1]; a++) {
          for (int b = pip_start_[pb]; b < pip_start_[pb + 1]; b++) f(a, b);
        }
      }
    }
  }

  uint16_t money_side_value (int mover_state, size_t j) const {
    // The opponent's state after the mover's play: flip C = C, M = O, O = M.
    if (mover_state == BTS_CENTERED) return money_.vc[j];
    return mover_state == BTS_MINE ? money_.vo[j] : money_.vm[j];
  }

  double money_nd (int a, int b, int state) const {
    double nd = 0;
    for (int k = 0; k < 21; k++) {
      double best = -9;
      for (int t = move_start_[a * 21 + k]; t < move_start_[a * 21 + k + 1]; t++) best = std::max(best, money_after_play(moves_[t], b, state));
      nd += weight_[k] * best;
    }
    return nd / 36;
  }

  double match_nd (int a, int b, int state, int v, double win) const {
    double nd = 0;
    for (int k = 0; k < 21; k++) {
      double best = -9;
      for (int t = move_start_[a * 21 + k]; t < move_start_[a * 21 + k + 1]; t++) {
        int a2 = moves_[t];
        best = std::max(best, a2 == 0 ? win : match_after_play(a2, b, state, v));
      }
      nd += weight_[k] * best;
    }
    return nd / 36;
  }
};

}  // namespace bgdb

#endif  // BGDB_BEAROFF_TS_HPP
