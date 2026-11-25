/*
local-engine/js/rootSplit.mjs — Merge a checker decision that several engines
searched in parts, one part per range of root candidates.

A checker decision at ply ≥ 1 scores every legal play at 0-ply (the
prescan) and searches the first ROOT_FILTER plays of that ranking deeper.
evalCheckerPart searches only the ranks rankLo .. rankHi − 1 and returns
every play in prescan order, so parts over disjoint rank ranges can run in
different engines. mergeParts then does what the last two steps of
bgdb_eval_checker do in C: it takes each rank below `keep` from the part
that searched it, stable-sorts those plays by cubeful equity, best first,
and appends the other plays in prescan order. JS's sort is stable, and
float32 values read into JS numbers compare as they do in C, so the merge
gives the same list as one engine.

Each part repeats the prescan, so the merged leafCalls (the sum over the
parts) is one engine's count plus (parts − 1) × the prescan's.

Exports: ROOT_FILTER, mergeParts()
*/

/** BGDB_ROOT_FILTER in src/bgdb_engine.h: the root candidates searched at ply ≥ 1. */
export const ROOT_FILTER = 8

/**
 * @param {Array<object>} parts [{ rankLo, rankHi, result: { candidates, leafCalls } }], covering every rank below keep
 * @param {number} keep the ranks searched: the smaller of the play count and ROOT_FILTER
 * @returns {object} { candidates, leafCalls }, as one engine's evalChecker returns them
 */
export function mergeParts (parts, keep) {
  const searched = []
  for (let k = 0; k < keep; k++) {
    const part = parts.find(p => p.rankLo <= k && k < p.rankHi)
    if (!part) throw new Error(`mergeParts: no part searched rank ${k}`)
    searched.push(part.result.candidates[k])
  }
  searched.sort((a, b) => b.cubefulEquity - a.cubefulEquity)
  return {
    candidates: [...searched, ...parts[0].result.candidates.slice(keep)],
    leafCalls: parts.reduce((sum, p) => sum + p.result.leafCalls, 0),
  }
}
