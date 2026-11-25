/*
analysis/met.js — Match Equity Table helper.

Wraps the bundled Kazaross-XG2 pre-Crawford table (src/config/met.json) and
adds the derivations needed to answer "what is the trailer's probability of
winning the match from this score state?":

  - Crawford game lookup (the trailer must win this game; if not, match
    over).
  - Post-Crawford live/dead cube branches (trailer can free-double from
    here on, doubling the value of every won game).
  - Cube-aware match equity at mid-game (the cube on the table can change
    the value of the next game outcome and thereby shift match equity).

For the progression-graph dock we mostly care about the score-aware pre-
Crawford lookup at game boundaries; per-decision match equity is then
derived by weighting the candidate's per-outcome game probabilities
(win / gammon / backgammon, mirror for loss) against the MET values at
each possible new score.

Provenance and approximation
----------------------------
The table is Neil Kazaross's Kazaross-XG2 (the modern reference table used
by XG and the default in GNU Backgammon) at FULL precision: the 25×25
pre-Crawford matrix plus the 25-entry post-Crawford vector, as published in
Tom Keith, "The Kazaross-XG2 Match Equity Table" (2013),
<https://bkgm.com/articles/Keith/KazarossXG2MET/index.html>. Beyond 25-away
the lookup clamps to the edge (gnubg extrapolates there; the difference is
far below anything we surface). The Crawford and post-Crawford derivations
follow the standard formulas (see comments in the helpers below).

MWC ↔ EMG conversions
---------------------
getME / mwc2eq / eq2mwc implement the standard "equivalent to money game"
normalization used by XG, Snowie, and gnubg: equity −1 ⇔ the mover's MWC
after losing `cube` points now, +1 ⇔ MWC after winning `cube` points now,
linear in between (see the bkgm.com glossary entry for normalized equity
and Rick Janowski's cubeful-equity literature). The SGF parser needs them
because gnubg stores cube analysis (`DA[…]`) as raw Match Winning Chances
at match play; turning those back into the normalized cubeful equities the
canonical Match uses requires the same MET and anchor points the writer
used. These work in gnubg seat terms (player 0 / player 1) — the SGF
parser maps seats before calling. Validated numerically against GNU
Backgammon 1.07 output and gnubg-written SGF fixtures (met.golden.json
pins the full grid).

Pure module: no Vue, no I/O. All inputs are plain numbers / strings.

Exports: metValue, matchEquity, matchEquityAfter, getME, mwc2eq, eq2mwc,
         MET_TABLE
*/

import metTable from '../config/met.js'

export const MET_TABLE = Object.freeze(metTable)

const PRE = metTable.pre
const POST = metTable.post
const MAX_AWAY = PRE.length

function clamp01 (v) {
  if (v < 0) return 0
  if (v > 1) return 1
  return v
}

function clampAway (away) {
  if (away < 1) return 1
  if (away > MAX_AWAY) return MAX_AWAY
  return Math.round(away)
}

/*
  Pre-Crawford trailer-wins-match probability. (trailerAway, leaderAway)
  are both 1-based "points away from winning the match" counts (e.g. for
  a 7-pt match with score 2-3, trailer is 5-away and leader is 4-away).
  At trailerAway === leaderAway the table is exactly 0.5; the asymmetry
  grows as the gap widens.

  Out of bounds: clamped to the 15-away edge. Negative away values are
  nonsense (player has already won); we still return a value so callers
  don't have to special-case "match over" — but match-equity callers
  should check the score state first.
*/
/** @returns {number} probability in [0, 1] */
export function metValue (trailerAway, leaderAway) {
  const t = clampAway(trailerAway)
  const l = clampAway(leaderAway)
  return PRE[t - 1][l - 1]
}

/*
  Top-level match-equity lookup for a *current* score state. Returns the
  probability that each side wins the match from this score.

  Crawford / post-Crawford is NOT special-cased here: Kazaross-XG2 (and
  every published MET) builds Crawford and post-Crawford structure
  directly into the table values. The cell at (1-away, k-away) IS the
  Crawford-game equity for that score, not "trailer's chance to win this
  game". Special-casing on top of that would double-count and produce
  the bug where leader-at-1-away shows 50% instead of ~75-85%.

  Money games (matchLength === null) return 0.5/0.5 — match equity is
  undefined for a money game; the caller should not graph it.
*/
/** @returns {{ bottom: number, top: number }} */
export function matchEquity ({ matchLength, scoreBottom, scoreTop }) {
  if (matchLength == null) return { bottom: 0.5, top: 0.5 }
  const bottomAway = matchLength - scoreBottom
  const topAway = matchLength - scoreTop
  if (bottomAway <= 0) return { bottom: 1, top: 0 }
  if (topAway <= 0) return { bottom: 0, top: 1 }

  // Table lookup. The MET is symmetric in (t, l), so we just pick a
  // consistent perspective (bottom's away) and read its cell.
  const bottomProb = metValue(bottomAway, topAway)
  return { bottom: bottomProb, top: 1 - bottomProb }
}

/*
  Match-winning probability for gnubg seat `player` (0 or 1) from score
  (score0, score1) in a match to `matchTo`, GIVEN that seat `whoWins` is
  about to win `points` points. `crawford` is true when the CURRENT game is
  the Crawford game.

  Derivation is a straight MET lookup at the score after the hypothetical
  result: credit the winner's points, re-express both sides as away counts,
  and read the published table — the pre-Crawford matrix normally, or the
  post-Crawford vector once the Crawford game is in play (the current game
  is Crawford, or a side already sits at 1-away, making every following
  game post-Crawford). Away counts beyond the table edge clamp (gnubg
  extrapolates there; immaterial at real match lengths). Validated
  numerically against GNU Backgammon 1.07 (see met.golden.json).
*/
/** @returns {number} probability in [0, 1] that `player` wins the match */
export function getME (score0, score1, matchTo, player, points, whoWins, crawford) {
  const away0 = matchTo - score0 - (whoWins === 0 ? points : 0)
  const away1 = matchTo - score1 - (whoWins === 1 ? points : 0)

  // The hypothetical result wins the match outright.
  if (away0 <= 0) return player === 0 ? 1 : 0
  if (away1 <= 0) return player === 1 ? 1 : 0

  // Look up the appropriate published probability and note which seat it
  // belongs to: the pre-Crawford matrix cell is seat 0's; the post-Crawford
  // vector entry is the TRAILER's (the side not at 1-away).
  let prob
  let probSeat
  if (crawford || matchTo - score0 === 1 || matchTo - score1 === 1) {
    probSeat = away0 === 1 ? 1 : 0
    prob = POST[clampAway(probSeat === 0 ? away0 : away1) - 1]
  } else {
    probSeat = 0
    prob = PRE[clampAway(away0) - 1][clampAway(away1) - 1]
  }
  return player === probSeat ? prob : 1 - prob
}

/*
  The two MWC anchor points of the EMG normalization: the mover's match-
  winning chances if they win / lose `cube` points outright from this score
  state. `ci` is a gnubg-style cubeinfo: { score0, score1, matchTo, cube,
  fMove, crawford } with fMove the gnubg seat (0/1) on roll / making the
  decision.
*/
function emgAnchors (ci) {
  const opponentSeat = ci.fMove === 0 ? 1 : 0
  return {
    win: getME(ci.score0, ci.score1, ci.matchTo, ci.fMove, ci.cube, ci.fMove, ci.crawford),
    lose: getME(ci.score0, ci.score1, ci.matchTo, ci.fMove, ci.cube, opponentSeat, ci.crawford),
  }
}

/*
  MWC → normalized (EMG) equity: the linear map sending the lose anchor to
  −1 and the win anchor to +1, i.e. eq = (2·mwc − (win + lose)) / (win −
  lose). Extrapolates outside the anchors, as the definition requires
  (gammons and the cube can push MWC past a plain win/loss).
*/
/** @returns {number} normalized equity */
export function mwc2eq (mwc, ci) {
  const { win, lose } = emgAnchors(ci)
  return (2 * mwc - (win + lose)) / (win - lose)
}

/*
  Normalized (EMG) equity → MWC — the inverse map: mwc = (eq·(win − lose) +
  (win + lose)) / 2.
*/
/** @returns {number} match winning chance in [0, 1] */
export function eq2mwc (eq, ci) {
  const { win, lose } = emgAnchors(ci)
  return 0.5 * (eq * (win - lose) + (win + lose))
}

/*
  Per-decision match equity. Expands a candidate's per-outcome game-
  winning probabilities (cumulative: win, gammon, backgammon, and the
  mirror for losing) into expected match equity at the score state
  AFTER this decision plays out.

  Inputs:
    matchLength, scoreBottom, scoreTop  — current pre-decision score
    cubeValue                           — the cube on the table (1, 2, 4, ...)
    crawfordState                       — 'crawford' | 'post-crawford' | null
    cand                                — the analyzed candidate, with
      .winPct, .gammonPct, .bgPct          (bottom's cumulative wins, %)
      .oppWinPct, .oppGammonPct, .oppBgPct (top's cumulative, %)
    activePlayer                        — 'bottom' | 'top'

  Returns bottom's expected match equity after the decision. Top's = 1 -
  bottom's. Money games return 0.5/0.5.

  This is the version the progression graph reads for true match equity.
  At game boundaries the line jumps to reflect the new score; mid-game
  it tracks per-decision swings smoothly.
*/
/** @returns {{ bottom: number, top: number }} */
export function matchEquityAfter ({
  matchLength, scoreBottom, scoreTop, cubeValue = 1, cand, activePlayer,
}) {
  if (matchLength == null) return { bottom: 0.5, top: 0.5 }
  if (!cand) return matchEquity({ matchLength, scoreBottom, scoreTop })

  // Candidate eval percentages are stored from the ACTIVE player's POV
  // (XG convention). Convert to bottom's POV so the outcome table can
  // step the bottom/top score directly.
  const isBottomActive = activePlayer === 'bottom'
  const bottomWin = (isBottomActive ? cand.winPct : cand.oppWinPct) / 100
  const bottomGammon = (isBottomActive ? cand.gammonPct : cand.oppGammonPct) / 100
  const bottomBg = (isBottomActive ? cand.bgPct : cand.oppBgPct) / 100
  const topWin = (isBottomActive ? cand.oppWinPct : cand.winPct) / 100
  const topGammon = (isBottomActive ? cand.oppGammonPct : cand.gammonPct) / 100
  const topBg = (isBottomActive ? cand.oppBgPct : cand.bgPct) / 100

  // Cumulative percentages → exclusive bands.
  const bWinOnly = Math.max(0, bottomWin - bottomGammon)
  const bGmOnly = Math.max(0, bottomGammon - bottomBg)
  const bBg = bottomBg
  const tWinOnly = Math.max(0, topWin - topGammon)
  const tGmOnly = Math.max(0, topGammon - topBg)
  const tBg = topBg

  // Score deltas per outcome. Normal win = cube value, gammon = ×2, bg = ×3.
  const outcomes = [
    { p: bWinOnly, dBottom: cubeValue, dTop: 0 },
    { p: bGmOnly, dBottom: cubeValue * 2, dTop: 0 },
    { p: bBg, dBottom: cubeValue * 3, dTop: 0 },
    { p: tWinOnly, dBottom: 0, dTop: cubeValue },
    { p: tGmOnly, dBottom: 0, dTop: cubeValue * 2 },
    { p: tBg, dBottom: 0, dTop: cubeValue * 3 },
  ]

  let bottomME = 0
  let totalProb = 0
  for (const o of outcomes) {
    if (o.p <= 0) continue
    const newBottom = scoreBottom + o.dBottom
    const newTop = scoreTop + o.dTop
    const me = matchEquity({
      matchLength,
      scoreBottom: newBottom,
      scoreTop: newTop,
    })
    bottomME += o.p * me.bottom
    totalProb += o.p
  }

  // If candidate probabilities didn't sum to 1 (rare; XG sometimes
  // truncates) normalize so the result is still a valid probability.
  if (totalProb > 0 && Math.abs(totalProb - 1) > 1e-6) bottomME /= totalProb
  bottomME = clamp01(bottomME)
  return { bottom: bottomME, top: 1 - bottomME }
}
