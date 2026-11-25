/*
parsers/constants.js — Enum-style constants and the error-class classifier.

Single source of truth for every "magic string" the canonical Match shape uses
(action type, error class, ply label, player position, cube owner, source
format). Every value is a stable lowercase-kebab string so JSON round-trips
without surprises.

Error-class thresholds are provisional. They are XG-aligned (per
docs/specs/2026-05-11-backgammondb-v1-design.md § 7) but the exact boundaries will
be confirmed against XG's reference during the parser milestone. If they need
tweaking, change them here only.

Exports:
  ERROR_CLASS, ERROR_CLASS_ORDER, ERROR_CLASS_LABELS, ERROR_CLASS_COLORS, BEST_MOVE_COLOR,
  NEUTRAL_RING_COLOR, ERROR_THRESHOLDS, CUBE_OBVIOUSNESS_THRESHOLDS, PLY_LABEL,
  XG_HUMAN_LEVEL, XG_PLAYER_LEVELS, XG_PLAYER_LEVEL_ORDER, GREBE_LEVEL, PLAYER, CUBE_OWNER,
  ACTION_TYPE, SOURCE, classifyEquityLoss(), classifyCubeObviousness(),
  xgPlayerLevel(), LUCK_BANDS, classifyLuck()
*/

export const ERROR_CLASS = Object.freeze({
  // The bottom band — equity loss is within the user's error threshold,
  // i.e. nothing to flag. Distinct from "the literal best candidate
  // (candidate index 0)", which is referred to as "best" everywhere it
  // appears as a singleton (overlay, candidate-list label).
  GOOD: 'good',
  DOUBTFUL: 'doubtful',
  BAD: 'bad',
  VERY_BAD: 'very-bad',
  BLUNDER: 'blunder',

  // A really bad blunder — a loss beyond the howler boundary (−0.2 by
  // default, both in analysis.json and the settings store; user-adjustable
  // like every other band). First-class in the default table, the live
  // table, and every display / filter layer.
  HOWLER: 'howler',
})

// Every error class, least-bad first — the canonical severity ordering for
// "this class or worse" comparisons and band-ordered lists. Matches the
// ERROR_THRESHOLDS band order.
export const ERROR_CLASS_ORDER = Object.freeze([
  ERROR_CLASS.GOOD,
  ERROR_CLASS.DOUBTFUL,
  ERROR_CLASS.BAD,
  ERROR_CLASS.VERY_BAD,
  ERROR_CLASS.BLUNDER,
  ERROR_CLASS.HOWLER,
])

// Human-readable labels for each error class — shared by the candidate badge,
// the move-list dot tooltip, and anywhere else a class needs to read as prose
// (e.g. "Very bad" rather than the raw "very-bad" key).
export const ERROR_CLASS_LABELS = Object.freeze({
  [ERROR_CLASS.GOOD]: 'Good',
  [ERROR_CLASS.DOUBTFUL]: 'Doubtful',
  [ERROR_CLASS.BAD]: 'Bad',
  [ERROR_CLASS.VERY_BAD]: 'Very bad',
  [ERROR_CLASS.BLUNDER]: 'Blunder',
  [ERROR_CLASS.HOWLER]: 'Howler',
})

/*
  Canonical color for each error class — the single source of truth for the
  green→red→fuchsia quality ramp. Every place that paints a move by quality
  reads from here so the board, action lists, and equity labels speak one
  color language. Three representations, kept in lockstep (each `text`/`bg`
  Tailwind class is the exact match of its `hex`):
    hex  — for SVG fills/strokes (board move-arrows, cube decision ring)
    text — Tailwind text-* class for colored equity labels
    bg   — Tailwind bg-* class for solid quality dots
  Context-specific styles elsewhere (filter-tab tints, candidate borders,
  label pills) intentionally use opacity/shade variants of these same hues
  rather than these exact tokens.
*/
export const ERROR_CLASS_COLORS = Object.freeze({
  [ERROR_CLASS.GOOD]: Object.freeze({ hex: '#34d399', text: 'text-emerald-400', bg: 'bg-emerald-400' }),
  [ERROR_CLASS.DOUBTFUL]: Object.freeze({ hex: '#fde047', text: 'text-yellow-300', bg: 'bg-yellow-300' }),
  [ERROR_CLASS.BAD]: Object.freeze({ hex: '#fb923c', text: 'text-orange-400', bg: 'bg-orange-400' }),
  [ERROR_CLASS.VERY_BAD]: Object.freeze({ hex: '#fb7185', text: 'text-rose-400', bg: 'bg-rose-400' }),
  [ERROR_CLASS.BLUNDER]: Object.freeze({ hex: '#ef4444', text: 'text-red-500', bg: 'bg-red-500' }),
  [ERROR_CLASS.HOWLER]: Object.freeze({ hex: '#d946ef', text: 'text-fuchsia-500', bg: 'bg-fuchsia-500' }),
})

// The best-move suggestion overlay is NOT an error class — it's a separate
// "the engine's pick" indicator, kept its own green and distinct from the
// played-move quality ramp above.
export const BEST_MOVE_COLOR = '#22c55e'

// Cube decision ring color when there's no error class to encode (the
// decision exists but carries no analysis) — a neutral white that flags
// "this is the decision" without claiming good or bad.
export const NEUTRAL_RING_COLOR = 'rgba(255, 255, 255, 0.85)'

// Played-move arrow color for an unanalyzed move (null error class) — a
// neutral gray. The quality ramp's green would read as "good", which is a
// claim no one has evaluated.
export const UNANALYZED_ARROW_COLOR = '#9ca3af'

/*
  Equity-loss boundaries, sorted from least-bad to worst.
  Loaded from src/config/analysis.json so the thresholds can be tuned
  (or eventually exposed as a user preference) without code edits.
  An equity loss `eq` (non-positive) belongs to the first band whose `min`
  boundary it meets (eq >= min). A final howler band catches everything
  below the last configured threshold (the blunder band's −0.2), matching
  the six-band shape the live user table emits (userSettings
  buildErrorThresholds).
*/
import analysisConfig from '../config/analysis.js'
export const ERROR_THRESHOLDS = Object.freeze([
  ...analysisConfig.errorThresholds.map(b => Object.freeze({ ...b })),
  { class: ERROR_CLASS.HOWLER, min: -Infinity },
])

/*
  Cubeful-equity gaps that classify a double as "obvious" — see analysis.json
  for the full description of each threshold.
*/
export const CUBE_OBVIOUSNESS_THRESHOLDS = Object.freeze({
  optionalGap: analysisConfig.cubeObviousness.optionalGap,
  noDoubleGap: analysisConfig.cubeObviousness.noDoubleGap,
  tooGoodGap: analysisConfig.cubeObviousness.tooGoodGap,
  veryNegative: analysisConfig.cubeObviousness.veryNegative,
})

export const PLY_LABEL = Object.freeze({
  BOOK: 'book',

  // GNU Backgammon evaluates tail candidates at 0-ply (its static eval);
  // XG's minimum is 1-ply, so this label only appears on SGF imports.
  ZERO_PLY: '0-ply',
  ONE_PLY: '1-ply',
  TWO_PLY: '2-ply',
  THREE_PLY: '3-ply',
  THREE_PLY_RED: '3-ply red',
  FOUR_PLY: '4-ply',
  FIVE_PLY: '5-ply',
  SIX_PLY: '6-ply',
  SEVEN_PLY: '7-ply',
  XGR: 'XGR',
  XGR_PLUS: 'XGR+',
  XGR_PLUS_PLUS: 'XGR++',
  ROLLOUT: 'rollout',
})

// XG stores each seat's engine strength in the header-match record as
// CompLevel1 / CompLevel2 (canonical `players.{bottom,top}.computerLevel`).
// -1 is XG's sentinel for a human seat. The positive codes are the documented
// PLAYERLEVEL ply-depths (extremegammon.com/xgformat.aspx); the negative codes
// for the weakened sub-Expert presets are NOT published — they were
// reverse-engineered from computer-vs-computer sample matches, one per preset,
// and locked in by __levelFixtures__/ + playerLevel.test.js. Weak presets are
// odd negatives descending by 2 (-3,-5,-7,-9); `engine` is null for them
// because they don't map to a clean ply depth.
export const XG_HUMAN_LEVEL = -1

export const XG_PLAYER_LEVELS = Object.freeze({
  '-9': { preset: 'Distracted', engine: null },
  '-7': { preset: 'Beginner', engine: null },
  '-5': { preset: 'Intermediate', engine: null },
  '-3': { preset: 'Advanced', engine: null },
  '0': { preset: 'Expert', engine: '1-ply' },
  '1': { preset: 'Professional', engine: '2-ply' },
  '2': { preset: 'eXtremeGammon', engine: '3-ply' },
  '12': { preset: 'Champion', engine: '3-ply red' },
  '1000': { preset: 'XG Roller', engine: 'XGR' },
  '1001': { preset: 'XG Roller+', engine: 'XGR+' },
  '1002': { preset: 'XG Roller++', engine: 'XGR++' },

  // Not an XG code: Grebe's seat in a game played against it in the
  // browser (play-against-Grebe plan Decision 9), far from every XG code.
  '3000': { preset: 'Grebe', engine: 'Smart' },
})

// Grebe's seat level in a played game (see XG_PLAYER_LEVELS).
export const GREBE_LEVEL = 3000

// The same presets ordered strongest → weakest, for filter dropdowns. Object key
// iteration order can't express this (numeric keys sort ascending, negatives stay
// in insertion order), so the order is listed explicitly. Note eXtremeGammon
// (full 3-ply) outranks Champion (reduced "3-ply red"). Grebe at Smart plays
// at about gnubg 2-ply strength, so it sits directly before Professional
// (XG's 2-ply).
export const XG_PLAYER_LEVEL_ORDER = Object.freeze([1002, 1001, 1000, 2, 12, 3000, 1, 0, -3, -5, -7, -9])

export const PLAYER = Object.freeze({
  TOP: 'top',
  BOTTOM: 'bottom',
})

export const CUBE_OWNER = Object.freeze({
  TOP: 'top',
  BOTTOM: 'bottom',
  CENTER: 'center',
})

export const ACTION_TYPE = Object.freeze({
  CHECKER: 'checker',
  DOUBLE: 'double',
  TAKE_OR_PASS: 'take-or-pass',
  GAME_END: 'game-end',
})

export const SOURCE = Object.freeze({
  XG: 'xg',

  // An SGF match file — GNU Backgammon saves, plus Jellyfish-lineage tools
  // that follow the same backgammon SGF mapping. The format is the source;
  // which engine ANALYZED the match lives in meta.analysis.engine.
  SGF: 'sgf',

  // A .mat match file — the plain-text Jellyfish format exported by XG,
  // Backgammon Galaxy, GNU Backgammon, and Jellyfish-lineage tools. Carries
  // no analysis by construction (dice, moves, cube actions, results only), so
  // every .mat import lands on the fully-unanalyzed path (meta.analysis.engine
  // null, analysis null on every action) and the built-in engine's Evaluate
  // affordance supplies decisions on demand.
  MAT: 'mat',

  // A position the user loaded from a share URL and saved. Not a full match —
  // it's one decision, persisted so it shows up in Saved Positions but is
  // filtered out of the match library list (where it doesn't belong).
  SHARE: 'share',

  // A game or match played against Grebe on /play (play-against-Grebe plan
  // Task 8). It is graded at Smart as it is played and has no fingerprint,
  // because no file can re-import it.
  PLAY: 'play',
})

/*
  Classify an equity loss against a band table. Defaults to the bands loaded
  from analysis.json; callers that want the user's live preference pass the
  table from useUserSettingsStore().errorThresholds.
*/
/** @returns {'good' | 'doubtful' | 'bad' | 'very-bad' | 'blunder' | 'howler'} */
export function classifyEquityLoss (equityLoss, thresholds = ERROR_THRESHOLDS) {
  for (const band of thresholds) {
    if (equityLoss >= band.min) return band.class
  }
  return ERROR_CLASS.HOWLER
}

/*
  Classifies a cube decision as "obvious" or "non-obvious" per the XG2
  manual §Performance "5. Decisions" (the rules and the 0.200 constants are
  the manual's own, quoted in analysis.json). The .xg file format carries a
  per-decision relevancy flag ONLY for checker moves (EngineStructBestMove's
  `Irrevalent` trailer byte — see engineStruct.js); cube records have no
  such flag, so obviousness must be recomputed from the stored scenario
  equities exactly as XG's report does. Shared by the XG and SGF parsers so
  both formats apply the SAME PR exclusion convention (ours follows XG's,
  whatever engine analyzed the match). A decision is obvious when any of:
    - Optional double — equity before doubling and after doubling is THE
      SAME (manual wording), and the opponent's correct answer is a PASS:
      the no-double equity equals the cash. A no-double that ties
      double/TAKE is NOT optional to XG. XG breaks that tie toward the
      double: it stores errCube 0.0001 for holding even when equB and
      equDouble are bit-identical (match-08-07-2026 g8, match-15-05-2026
      g3), and it counts the double made in that spot as a decision
      (match-12-11-2026 g5: a post-Crawford 4-away double at 0.4858 =
      0.4858; counting it gives XG's reported 173 decisions and PR 10.89
      for Advanced, excluding it gives 172 and 10.96). A no-double
      that ties the cash stores errCube 0 for both plays: a true wash.
      optionalGap is an engine-noise equality guard, not a window: a
      1.8e-6 cash gap is XG-equal (match-08-07-2026 g3), while a 0.0028
      cash gap is a counted decision (match-12-05-2026 g2, a doubled
      cash) — hence 1e-5, between those bounds.
    - Obvious no-double — equNoDouble is at least 0.200 larger than the
      equity after doubling (opp's best response).
    - Obvious too-good — equNoDouble is at least 0.200 larger than the
      drop equity (e.g. position is so winning that a cashout costs gammons).
    - Very negative — both equNoDouble and the post-double realized equity
      are below veryNegative (-1.0): the game is already lost outright, so
      the cube is moot. The threshold is a full game's equity down on
      purpose — merely trailing (e.g. -0.55, which XG still counts as a
      real cube decision) must not be skipped; only genuinely hopeless
      positions (e.g. -2.80) are. Verified against match-13-05-2026 (a
      -2.80 double XG skips) and match-22-05-2026 (a -0.55 double XG keeps).
  Returns the reason string, or null if the decision is non-obvious.
*/
/** @returns {string | null} */
export function classifyCubeObviousness (equNoDouble, equDoubleTake, equDoublePass) {
  const { optionalGap, noDoubleGap, tooGoodGap, veryNegative } = CUBE_OBVIOUSNESS_THRESHOLDS
  const equAfterDouble = Math.min(equDoubleTake, equDoublePass)
  const oppShouldPass = equDoublePass <= equDoubleTake
  if (oppShouldPass && Math.abs(equNoDouble - equDoublePass) < optionalGap) return 'optional'
  if (equNoDouble - equAfterDouble >= noDoubleGap) return 'obvious-no-double'
  if (equNoDouble - equDoublePass >= tooGoodGap) return 'obvious-too-good'
  if (equNoDouble < veryNegative && equAfterDouble < veryNegative) return 'very-negative'
  return null
}

/*
  Whether a cube OFFER decision is obvious, the gate the SGF parser and the
  local sweep share (src/engine/localSweep.js), so a Grebe sweep and a gnubg
  sweep count the same decisions toward PR. A double decision is never
  obvious when the player actually doubled; an optional cube counts when it
  cost equity; an unavailable cube is a non-decision outright. Equities are
  the doubler's.
*/
/** @returns {{ obvious: boolean, obviousReason: string|null }} */
export function cubeOfferObviousness ({ noDouble, doubleTake, doublePass, doubled, available = true, errorEquity }) {
  const obviousReason = classifyCubeObviousness(noDouble, doubleTake, doublePass)
  const optionalAndNoError = obviousReason === 'optional' && errorEquity === 0
  const obvious = !available || (!doubled
    && obviousReason !== null
    && (obviousReason !== 'optional' || optionalAndNoError))
  return { obvious, obviousReason }
}

/*
  XG's per-roll luck descriptor table (from analysis.json). A per-roll luck
  value falls into the first band whose `max` it is below, ordered most-unlucky
  to most-lucky. The open top band's sentinel max is resolved to Infinity here.
*/
export const LUCK_BANDS = Object.freeze(
  analysisConfig.luck.bands.map((b, i, arr) =>
    Object.freeze({ name: b.name, max: i === arr.length - 1 ? Infinity : b.max })),
)

/*
  Classify a per-roll luck value into XG's descriptive band name ("Very lucky",
  "It's in the wrist", "Not your day", …). Input is the signed per-roll average
  (luckEquity / total rolls), not a cumulative cost.
*/
/** @returns {string} */
export function classifyLuck (perRoll) {
  for (const band of LUCK_BANDS) {
    if (perRoll < band.max) return band.name
  }
  return LUCK_BANDS[LUCK_BANDS.length - 1].name
}

/*
  Decode a canonical `computerLevel` int into the player's computer status and
  human-readable labels. Kept as a lookup (not persisted) so the canonical Match
  only stores the raw int — existing imports gain the labels with no reimport.
  An unrecognized computer code (future XG level) returns isComputer:true with
  null labels rather than throwing, so a new level degrades to "unknown bot".
*/
/** @returns {{ isComputer: boolean, preset: string|null, engine: string|null }} */
export function xgPlayerLevel (level) {
  if (level === XG_HUMAN_LEVEL || level == null) {
    return { isComputer: false, preset: null, engine: null }
  }
  const entry = XG_PLAYER_LEVELS[String(level)]
  return { isComputer: true, preset: entry?.preset ?? null, engine: entry?.engine ?? null }
}
