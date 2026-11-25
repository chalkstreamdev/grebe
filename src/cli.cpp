/*
 * cli.cpp - Native command-line driver for the local engine.
 *
 *   build/native/bgdb-cli --weights build/puretd-prob5-512-512-256-256.bin [--bearoff build/bearoff-os6.bin]
 *   build/native-fox/bgdb-cli --weights ... --ogxf FILE.ogxf [--bearoff ...]
 *     the research build (make native-fox, eval_fox.h): a HedgeHog .ogxf
 *     network (Fox or Aureus) is the leaf in place of the PureTD net.
 *   build/native-hh/bgdb-cli --weights ... --ogxf FILE.ogxf --open-search
 *     the open mode (make native-hh, bgdb_set_open): HedgeHog's open
 *     search_community and cube code, with HedgeHog's own match equity table.
 *
 * Reads one JSON request per line on stdin and writes one JSON line per
 * request on stdout. It drives the native build without Node: the smoke
 * tests, the native side of the native/WASM parity check, and the
 * full-width 2-ply subsample (spike Task 8).
 *
 * Request:
 *   {"id": 1, "kind": "checker" | "cube" | "eval0", "ply": 2, "fullWidth": 0,
 *    "dice": [3, 1],
 *    "pos": {"me": [25 ints], "opp": [25 ints], "meBar": 0, "oppBar": 0,
 *            "cubeValue": 1, "cubeOwner": 0, "meAway": 0, "oppAway": 0,
 *            "crawford": 0, "jacoby": 0, "cubeEfficiency": 0.76},
 *    "options": {"simd": 1, "sparse": 1, "batch": 1, "tile": 4, "cube": 2, "bearoffTs": 1, "checker": 4}}
 * `options` is optional. It sets the lever switch (bgdb_set_options) before
 * the request runs, and the levers stay set for later requests. A field it
 * leaves out takes its default, the value in the example. `cube` is the
 * cube method (BGDB_CUBE_* in bgdb_engine.h); 2, the full recursion, is the
 * default. `bearoffTs` turns the two-sided bearoff table on (1, the
 * default) or off (0; bgdb_set_bearoff_ts). `checker` is the checker
 * method (BGDB_CHECKER_* in bgdb_engine.h; bgdb_set_checker_method); 4,
 * the leaf fold, is the default since 2026-11-12.
 * Response:
 *   {"id": 1, "ok": true, "ms": 12.3, "leafCalls": 9000, "result": {...}}
 * with engine-api field names (candidates, move, probabilities, ...).
 */

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "json.hpp"
#include "bgdb_engine.h"

using json = nlohmann::json;

static std::vector<uint8_t> read_file (const char* path) {
  std::ifstream f(path, std::ios::binary);
  if (!f) return {};
  return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

static bgdb_pos pos_from_json (const json& j) {
  bgdb_pos p;
  memset(&p, 0, sizeof(p));
  for (int i = 0; i < 25; i++) {
    p.me[i] = (uint8_t)(int)j["me"][i];
    p.opp[i] = (uint8_t)(int)j["opp"][i];
  }
  p.me_bar = (uint8_t)j.value("meBar", 0);
  p.opp_bar = (uint8_t)j.value("oppBar", 0);
  p.cube_value = j.value("cubeValue", 1);
  p.cube_owner = j.value("cubeOwner", 0);
  p.me_away = j.value("meAway", 0);
  p.opp_away = j.value("oppAway", 0);
  p.crawford = j.value("crawford", 0);
  p.jacoby = j.value("jacoby", 0);
  p.cube_efficiency = j.value("cubeEfficiency", 0.0f);
  return p;
}

static json probs_json (const float* p) {
  return {{"win", p[0]}, {"winGammon", p[1]}, {"winBackgammon", p[2]}, {"loseGammon", p[3]}, {"loseBackgammon", p[4]}};
}

int main (int argc, char** argv) {
  const char* weights_path = nullptr;
  const char* bearoff_path = nullptr;
  const char* ogxf_path = nullptr;
  bool open_search = false;
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--open-search")) open_search = true;
    else if (i + 1 >= argc) break;
    else if (!strcmp(argv[i], "--weights")) weights_path = argv[++i];
    else if (!strcmp(argv[i], "--bearoff")) bearoff_path = argv[++i];
    else if (!strcmp(argv[i], "--ogxf")) ogxf_path = argv[++i];
  }
  if (!weights_path) {
    fprintf(stderr, "usage: bgdb-cli --weights FILE [--bearoff FILE]\n");
    return 2;
  }
  std::vector<uint8_t> weights = read_file(weights_path);
  bgdb_engine* e = bgdb_open(weights.data(), weights.size());
  if (!e) { fprintf(stderr, "cannot load %s\n", weights_path); return 2; }
#ifdef BGDB_LEAF_FOX
  if (!ogxf_path || bgdb_open_fox(e, ogxf_path) != 0) { fprintf(stderr, "cannot load the HedgeHog network %s\n", ogxf_path ? ogxf_path : "(no --ogxf)"); return 2; }
  if (open_search) bgdb_set_open(e, 1);
#else
  if (ogxf_path || open_search) { fprintf(stderr, "--ogxf and --open-search need the research build (make native-fox or native-hh)\n"); return 2; }
#endif
  std::vector<uint8_t> bearoff;
  if (bearoff_path) {
    bearoff = read_file(bearoff_path);
    if (bgdb_set_bearoff(e, bearoff.data(), bearoff.size()) != 0) { fprintf(stderr, "cannot load %s\n", bearoff_path); return 2; }
  }

  bgdb_checker_result* cr = (bgdb_checker_result*)malloc(sizeof(bgdb_checker_result));
  std::string line;
  while (std::getline(std::cin, line)) {
    if (line.empty()) continue;
    json req = json::parse(line, nullptr, false);
    json res = {{"id", req.is_object() ? req.value("id", json()) : json()}};
    if (!req.is_object()) {
      res["ok"] = false;
      res["error"] = "bad_json";
      std::cout << res.dump() << "\n" << std::flush;
      continue;
    }
    if (req.contains("options")) {
      const json& o = req["options"];
      if (bgdb_set_options(e, o.value("simd", 1), o.value("sparse", 1), o.value("batch", 1), o.value("tile", 4), o.value("cube", BGDB_CUBE_FULL)) != 0 ||
          bgdb_set_bearoff_ts(e, o.value("bearoffTs", 1)) != 0 ||
          bgdb_set_checker_method(e, o.value("checker", BGDB_CHECKER_LEAF)) != 0) {
        res["ok"] = false;
        res["error"] = "bad_options";
        std::cout << res.dump() << "\n" << std::flush;
        continue;
      }
    }
    bgdb_pos p = pos_from_json(req["pos"]);
    std::string kind = req.value("kind", "checker");
    int ply = req.value("ply", 0);
    int full_width = req.value("fullWidth", 0);
    auto t0 = std::chrono::steady_clock::now();
    int rc = 0;
    if (kind == "checker") {
      rc = bgdb_eval_checker(e, &p, req["dice"][0], req["dice"][1], ply, full_width, cr);
      if (rc == 0) {
        json cands = json::array();
        for (int k = 0; k < cr->nplays; k++) {
          const bgdb_play& pl = cr->plays[k];
          json mv = json::array();
          for (int m = 0; m < pl.nmoves; m++) mv.push_back({pl.moves[m][0], pl.moves[m][1]});
          cands.push_back({{"move", mv}, {"successor", pl.successor}, {"probabilities", probs_json(pl.probs)},
                           {"cubelessEquity", pl.cubeless_equity}, {"cubefulEquity", pl.cubeful_equity},
                           {"evalPly", pl.eval_ply}});
        }
        res["result"] = {{"candidates", cands}};
        res["leafCalls"] = cr->leaf_calls;
      }
    } else if (kind == "cube") {
      bgdb_cube_result c;
      rc = bgdb_eval_cube(e, &p, ply, full_width, &c);
      if (rc == 0) {
        res["result"] = {{"probabilities", probs_json(c.probs)},
                         {"equities", {{"noDouble", c.no_double}, {"doubleTake", c.double_take}, {"doublePass", c.double_pass}}},
                         {"verdict", c.verdict}};
        res["leafCalls"] = c.leaf_calls;
      }
    } else if (kind == "eval0") {
      float probs[5];
      bgdb_eval_0ply(e, &p, probs);
      res["result"] = {{"probabilities", probs_json(probs)}};
    } else {
      rc = -1;
    }
    double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    res["ok"] = rc == 0;
    if (rc != 0) res["error"] = rc;
    res["ms"] = ms;
    std::cout << res.dump() << "\n" << std::flush;
  }
  free(cr);
  bgdb_close(e);
  return 0;
}
