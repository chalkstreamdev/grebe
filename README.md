<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/grebe-on-dark.svg">
  <img alt="Grebe" src="assets/grebe-on-light.svg" width="220">
</picture>

# Grebe

Grebe (Generally Reliable Engine for Backgammon Evaluation) is a backgammon engine that runs in WASM, in Node and in the browser. It answers checker plays, cube decisions and resignations, for money play with or without the Jacoby rule and for every match score.

Grebe is PureTD's five-output neural network inside a search built on HedgeHog, with a reduced 2-ply search, a cube recursion, a cube-efficiency rule by position class and bearoff tables. It is the engine that [BackgammonDB](https://backgammondb.com) runs in the browser. This is release 1.0: engine version `grebe-483a344b-d6bd25f1`, the first 8 hex digits of the WASM build's and the weights' sha256.

**How strong it is:** the head-to-head results against other open engines, the PR figures and how they were measured are at **https://backgammondb.com/grebe**. The games and the luck files are in this repo's data release.

**Credit:** the license is MIT, and it does not require credit. If you use Grebe, we ask that you say "Grebe by BackgammonDB" and link to https://backgammondb.com.

## Install

```sh
npm install @backgammondb/grebe
```

```js
import { loadGrebeNode } from '@backgammondb/grebe/node'

const grebe = await loadGrebeNode()
const answer = grebe.analyze('XGID=-b----E-C---eE---c-e----B-:0:0:1:31:0:0:0:0:10', { tier: 'smart' })
console.log(answer.candidates[0].move) // [[8, 5], [6, 5]]: 8/5 6/5
```

`examples/node.mjs` prints the best plays at both tiers and a cube decision. `examples/browser/` runs Grebe in a module Worker: serve this folder over HTTP and open `examples/browser/`.

## The API

### Loading

- `loadGrebeNode ({ root })` from `@backgammondb/grebe/node` reads the package's files from disk. `root` is the package folder as a file URL; the default is the installed package.
- `loadGrebe ({ baseUrl })` from `@backgammondb/grebe` fetches them over HTTP, for a browser or a Worker. `baseUrl` is the URL that the package's `dist/` and `data/` folders are served under.
- `createGrebe ({ createModule, weights, bearoff, wasmBinary })` starts an engine from files you load yourself: `createModule` is the default export of `dist/bgdb-engine.mjs`, and `weights` and `bearoff` are `data/puretd-prob5-512-512-256-256.bin` and `data/bearoff-os6-u16.bin`.

Each returns an engine with `analyze`, `resignValue`, `engineVersion` and `close`. The main module imports no Node built-in, so a bundler takes it as it is.

### `analyze (xgid, { tier, played })`

The XGID's dice decide the decision. With dice, it is a checker play. With dice `00`, it is the cube decision of the player on roll.

`tier` is `'quick'` (the default) or `'smart'`:

| Decision | Quick | Smart |
|---|---|---|
| Checker play, contact and bear-off | 1-ply | reduced 2-ply |
| Checker play, race | reduced 2-ply | reduced 2-ply |
| Cube decision | reduced 2-ply | reduced 2-ply |

`ply` in every answer counts plies as gnubg does: 0 is the bare network, and 1-ply searches the opponent's replies. XG counts one more, so Quick's 1-ply is XG's 2-ply, and Smart's reduced 2-ply is XG's 3-ply. `GREBE_TIERS` holds the table.

A checker answer:

```js
{
  engine: 'grebe', engineVersion: 'grebe-483a344b-d6bd25f1', kind: 'checker', tier: 'quick', ply: 1,
  candidates: [
    { move: [[8, 5], [6, 5]], probabilities: { win, winGammon, winBackgammon, loseGammon, loseBackgammon },
      cubelessEquity, cubefulEquity },
    // … best first
  ]
}
```

- The candidates are the top 8 plays by a 0-ply prescan, each searched at the tier's depth, best first by cubeful equity.
- A move is a list of `[from, to]` pairs in the mover's numbering: 24 is the far point, 25 the bar and 0 off. It is spelled as gnubg spells it: one pair per checker, with a checker that hits on the way kept as two pairs (`[[13, 7], [7, 2]]` is 13/7*/2).
- `played`, a move in the same form, adds that play to the answer when it ranks below the top 8, searched at the tier's depth. It is how an analysis grades the play that was made. A move that is not a legal play is left out.
- A roll with no legal play answers with no candidates.

A cube answer:

```js
{
  engine: 'grebe', engineVersion, kind: 'cube', tier, ply: 2, doubleAvailable: true,
  probabilities: { … },
  equities: { noDouble, doubleTake, doublePass },
  verdict: 'no-double' | 'double-take' | 'double-pass' | 'too-good'
}
```

The equities are cubeful, for the player who may double. Where no double is available (the Crawford game, or the opponent owns the cube), the answer is `doubleAvailable: false` with no figures.

Equities are normalized: in money play, points per unit of the cube; in match play, the normalized match equity (EMG) through the Kazaross-XG2 table.

### `resignValue (xgid, level, { tier })`

A resignation by the player on roll, at `level` `'single'`, `'gammon'` or `'backgammon'`. It answers `{ …, kind: 'resign', level, resignValue, playValue }`: the value of resigning and the value of playing on, both for the resigner on the equity scale above. Resigning is right when `resignValue ≥ playValue`, and the opponent should accept when `resignValue ≤ playValue`. With dice in the XGID, playing on is worth the best play; before the roll, the cube decision's best action. Before the roll where no double is available, the call throws: pass the XGID with the dice rolled.

### Other exports

- `ENGINE_VERSION`: `'grebe-483a344b-d6bd25f1'`.
- `GREBE_TIERS`: the depth per tier, decision kind and phase (`contact`, `race`, `bear-off`).
- `tableSlot (xgid)`: for a decision in the two-sided bearoff table's class, the engine of a pair that answers it, 0 or 1; `null` outside the class. See Performance.

## Performance

- **One engine per thread.** The engine holds scratch buffers, so run one per Worker or `worker_thread` for parallel work. On one core of a recent laptop, a Quick checker decision typically takes about a tenth of a second, and a Smart one about a second.
- **The two-sided bearoff table.** When both sides have one to six checkers, all home, and nobody is on the bar, a table answers exactly. The engine builds it for one match score, from the mover's side, and rebuilds it when the other side is on roll: about one second on a desktop. In a match bear-off, one engine rebuilds it at every turn. Keep two engines for that class and send each decision to `tableSlot (xgid)`'s engine: `examples/browser/worker.mjs` shows how. Money play and the other decisions need one engine.

## The native build

The C++ source builds a native command-line driver and the WASM module. The Makefile reads the test inputs from `data/`.

```sh
make native     # build/native/bgdb-cli and build/native/test_native
make test       # the native tests: parity with PureTD, the golden files, the bearoff tables
make test-long  # the same, with the long comparisons
make wasm       # build/bgdb-engine.mjs and .wasm; needs Emscripten 6.0.13 (emsdk_env.sh first)
make bearoff-ts # build/native/bearoff_ts, the two-sided table as a query tool
make clean
```

`make wasm` with Emscripten 6.0.13 gives the same bytes as `dist/bgdb-engine.wasm`, whose sha256 is in `dist/manifest.json`. Another compiler version can give different bytes; the package ships `dist/`, the build that the published figures measured.

`build/native/bgdb-cli --weights data/puretd-prob5-512-512-256-256.bin --bearoff data/bearoff-os6-u16.bin` reads one JSON request per line on stdin and writes one JSON line per answer. Its header comment (`src/cli.cpp`) gives the request: the position in the mover's numbering, the dice, the depth, the cube efficiency and the engine's options. The CLI applies no rule of its own. To answer as the package does, send:

| Decision | `ply` | `cubeEfficiency` | `options` |
|---|---|---|---|
| Checker play | the tier's depth (above) | 0.76 | the defaults |
| Cube, contact and race | 2 | 0.66 | `"cube": 3` |
| Cube, bear-off | 2 | 0.70 | `"cube": 2` |

Every request also sets `"bearoffTs": 1` when the position is in the two-sided table's class (see Performance), and `0` otherwise. The options stay set for later requests, so send all of them with every request. A bear-off in the table means that either side has every checker home, with no contact. The package also keeps the top 8 plays of a checker answer and spells each move as above; `js/grebe.mjs` is the reference.

Parts of the source carry `#ifdef BGDB_LEAF_FOX` blocks. They belong to a research build of BackgammonDB's that this repo does not include, and the builds above never define the flag.

## Rebuild the weights and the table

`data/` holds the two files the engine loads. You can rebuild both from PureTD:

1. Put PureTD (https://github.com/alexstrehl/puretd) at commit `18b0a80d258e388a2ed04b0f9d81993fb6723e1b` in `vendor/puretd/`. Keep the two C files that are already there: `nn_eval.h` is PureTD's own, and `nn_eval.c` is PureTD's own with one function removed (`NOTICE.md` § The outcome rules), so do not replace it with PureTD's copy. The tools also need its Python files and its checkpoint in `best_models/`, which the build does not.
2. Install numpy and torch from `tools/pyproject.toml`.
3. In `tools/`, run `python export_net.py` and `python export_bearoff.py`. They write `build/puretd-prob5-512-512-256-256.bin`, `build/bearoff-os6.bin`, `build/bearoff-os6-u16.bin` and `build/bearoff-parity.jsonl`, and the first prints the sha256 of the weights.

`src/met_kazaross_xg2.h` is generated from the match equity table in `js/lib/config/met.js` by a tool that is not in this repo.

## The dice of /play

`play/dice.js` is the dice that BackgammonDB's [/play](https://backgammondb.com/play) rolls in a game against Grebe. It is copied from the app at each snapshot, so it is the code the site runs. Its header says where the dice come from, when they are drawn, and how a draw becomes a face. It is not part of the engine's API, and the npm package does not include it.

## Licenses

Grebe is MIT (`LICENSE`). It builds on HedgeHog (MIT), PureTD (MIT), Highway (Apache-2.0 or BSD-3-Clause) and JSON for Modern C++ (MIT): `NOTICE.md` names the sources and the commits, and `LICENSES/` holds the texts. The data release (the head-to-head games, the luck files and the reports) is CC BY 4.0.

The source comments cite BackgammonDB's design documents, for example "spec Decision 17" or "the completeness plan". Those documents are internal and are not published. Each citation marks a rule that has a recorded reason.
