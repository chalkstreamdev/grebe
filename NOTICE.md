# Notices

Grebe is MIT-licensed (`LICENSE`). It is built on the work below. The full license texts are in `LICENSES/` and in each project's folder under `vendor/`.

## HedgeHog

- **Author:** Eran Lambooij
- **Source:** https://gitlab.com/eranlambooij/hedgehog-public, commit `e8847f498f7be8798c0b71314e83c8b4075f2043`
- **License:** MIT (`LICENSES/hedgehog-MIT.txt`, `vendor/hedgehog/LICENSE`)
- **What Grebe uses:** the board and the move generation, the cube decisions and Janowski's cubeful equity, from `vendor/hedgehog/src/`, which Grebe's own search (`src/`) builds on. HedgeHog's format specifications in its `docs/` are CC BY 4.0 and are not part of this tree.

HedgeHog vendors two libraries that Grebe's build reads:

- **Highway** (Google's SIMD library), in `vendor/hedgehog/hwy/`: Apache-2.0 or BSD-3-Clause, at your choice (`LICENSES/highway-LICENSE.txt`, `vendor/hedgehog/hwy/LICENSE`).
- **JSON for Modern C++** (Niels Lohmann), `vendor/hedgehog/lib/json.hpp`: MIT, stated in the file. The native command-line driver and the tests use it.

## PureTD

- **Author:** Alex Strehl
- **Source:** https://github.com/alexstrehl/puretd, commit `18b0a80d258e388a2ed04b0f9d81993fb6723e1b` (2026-10-15). The repo was named `backgammon-ai-engine` until 2026-11-13.
- **License:** MIT (`LICENSES/puretd-MIT.txt`, `vendor/puretd/LICENSE`)
- **What Grebe uses:** the trained five-output network (`data/puretd-prob5-512-512-256-256.bin`, exported from PureTD's checkpoint), its C forward pass (`vendor/puretd/c_inference/`), and its one-sided bearoff table (`data/bearoff-os6-u16.bin`, built with PureTD's code). `src/nn_simd.c` is derived from PureTD's `c_api/backend_simd.c`. The method that values each checker play after the next player's cube decision is PureTD's; the code for it is Grebe's.
- **Later versions of PureTD differ.** This notice describes the commit above. On 2026-11-18 PureTD replaced its board rules with a version of its own and removed its bearoff code.
- **One change to a vendored file:** `vendor/puretd/c_inference/nn_eval.c` is PureTD's file with one function and its call removed (§ The outcome rules). `nn_eval.h` is unchanged; its `prob5_board_sanity` flag has no effect in this tree.

## The outcome rules

After the network answers, Grebe zeroes the gammon and backgammon chances that the board rules out, and keeps the nested outcomes in order (`src/outcome_rules.c`).

- **Where the method comes from.** The rules reached Grebe through PureTD, which applies them in its Prob5Jan player. PureTD's source names the "impossible" rules of `SanityCheck` in GNU Backgammon 1.08 as their origin. GNU Backgammon is GPL software.
- **How Grebe's code was written.** Grebe does not ship PureTD's function. One session wrote a prose description of what the step must do, from PureTD's code and comments, without reading GNU Backgammon's source. A second session, which read that description and no other code, wrote `src/outcome_rules.c` and `src/outcome_rules.h`. The description is in this repo, word for word: `docs/specs/2026-11-25-grebe-outcome-rules.md`, which the two files cite.
- **What was checked.** The new function gives the same output as PureTD's, bit for bit, on 240 million comparisons over random boards of every kind. PureTD's function was then removed from `vendor/puretd/c_inference/nn_eval.c`.
- **The limits of that procedure.** It is not a certified clean room. The writer was an AI model, whose training data may include GNU Backgammon's source, and its isolation was an instruction that its log of opened files confirms. The description states the method's conditions and constants, because the output had to stay the same.

## The match equity table

Match play uses the Kazaross-XG2 match equity table by Neil Kazaross, as Tom Keith published it: "The Kazaross-XG2 Match Equity Table" (2013), https://bkgm.com/articles/Keith/KazarossXG2MET/index.html. It is in `js/lib/config/met.js` and, for the engine, in `src/met_kazaross_xg2.h`.
