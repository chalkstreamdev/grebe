// tools/bearoff_ts.cpp
//
// The two-sided bearoff table as a query tool (Grebe completeness plan Task
// 5): the harness's player `ts6` (harness/run_bearoff_ts.mjs) and the
// measure of the table's build time and memory. The table itself, its
// recursion and its rules are src/bearoff_ts.hpp, which the engine shares.
//
// Usage:
//   bearoff_ts [--stats]
//     answers queries on stdin, one per line:
//       "<id> <a1..a6> <b1..b6> <C|M>"   money: counts on points 1..6, on-roll side first
//       "<id> <a1..a6> <b1..b6> <C|M> <x> <y> <crawford 0|1> <post-Crawford 0|1> <cube value>"
//     with one line each on stdout:
//       {"id":"..","noDouble":x,"doubleTake":y,"doublePass":z}   (money: "win" too)
//     or {"id":"..","error":"..."}. A money query builds the money table on
//     the first one; a match query builds its score's tables when the score
//     differs from the last one, so send a score's queries together.
//   --stats prints each build's time and the tables' bytes on stderr.

#include <chrono>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <sstream>
#include <string>

#include "../src/bearoff_ts.hpp"

namespace {

bool read_side (std::istringstream& in, int counts[6]) {
  for (int p = 0; p < 6; p++) if (!(in >> counts[p])) return false;
  return true;
}

double seconds_since (std::chrono::steady_clock::time_point t0) {
  return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
}

}  // namespace

int main (int argc, char** argv) {
  bool stats = false;
  for (int i = 1; i < argc; i++) if (!std::strcmp(argv[i], "--stats")) stats = true;
  auto t0 = std::chrono::steady_clock::now();
  bgdb::BearoffTs ts;
  if (stats) fprintf(stderr, "setup: %.2f s\n", seconds_since(t0));

  std::string line;
  while (std::getline(std::cin, line)) {
    std::istringstream in(line);
    std::string id, state;
    int me[6], opp[6];
    in >> id;
    if (!read_side(in, me) || !read_side(in, opp) || !(in >> state) || (state != "C" && state != "M")) {
      printf("{\"id\":\"%s\",\"error\":\"bad query\"}\n", id.c_str());
      continue;
    }
    const int a = ts.index_of(me), b = ts.index_of(opp);
    if (a < 0 || b < 0) {
      printf("{\"id\":\"%s\",\"error\":\"outside the class\"}\n", id.c_str());
      continue;
    }
    const int st = state == "C" ? bgdb::BTS_CENTERED : bgdb::BTS_MINE;
    int x, y, crawford, pc, v;
    if (in >> x >> y >> crawford >> pc >> v) {
      if (x < 1 || y < 1 || x > MET_MAX_AWAY || y > MET_MAX_AWAY) {
        printf("{\"id\":\"%s\",\"error\":\"bad score\"}\n", id.c_str());
        continue;
      }
      if (!ts.has_match(x, y, crawford, pc)) {
        t0 = std::chrono::steady_clock::now();
        ts.build_match(x, y, crawford, pc);
        if (stats) fprintf(stderr, "match %d-away %d-away crawford %d pc %d: %.2f s, tables %.1f MB\n", x, y, crawford, pc, seconds_since(t0), ts.bytes() / 1048576.0);
      }
      bgdb::BtsCube c;
      if (!ts.match_cube(a, b, st, v, &c)) {
        printf("{\"id\":\"%s\",\"error\":\"no such cube state\"}\n", id.c_str());
        continue;
      }
      printf("{\"id\":\"%s\",\"noDouble\":%.7f,\"doubleTake\":%.7f,\"doublePass\":%.7f,\"mwc\":true}\n", id.c_str(), c.no_double, c.double_take, c.double_pass);
    } else {
      if (!ts.has_money()) {
        t0 = std::chrono::steady_clock::now();
        ts.build_money();
        if (stats) fprintf(stderr, "money: %.2f s, tables %.1f MB\n", seconds_since(t0), ts.bytes() / 1048576.0);
      }
      bgdb::BtsCube c = ts.money_cube(a, b, st);
      printf("{\"id\":\"%s\",\"noDouble\":%.7f,\"doubleTake\":%.7f,\"doublePass\":1,\"win\":%.7f}\n", id.c_str(), c.no_double, c.double_take, ts.money_win(a, b));
    }
    fflush(stdout);
  }
  return 0;
}
