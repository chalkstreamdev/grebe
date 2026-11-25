/*
local-engine/js/resign.mjs — The resign evaluation: the two errors of a
resignation from the value of playing on (Grebe completeness plan Task 7).

A resignation of level k (1 single, 2 gammon, 3 backgammon) gives the
opponent k times the cube. It is judged against the value of playing on,
for the resigner, on the same scale as the engine's cubeful equities:
  - money: the cube-normalized equity, so a resignation is worth −k;
  - match play: the normalized equity (EMG) at the current cube, from the
    match-winning chance after the opponent wins k × cube points, through
    the app's Kazaross-XG2 table (src/analysis/met.js getME and mwc2eq).
    A single is then exactly −1; a gammon is −2 only where the table makes
    it so, and a gammon that the score makes worthless costs no more than a
    single.
Both decisions turn on one comparison, the value of playing on against the
resign value:
  - the resigner errs by resigning when playing on is worth more: error =
    resignValue − playValue, else 0;
  - the opponent errs by accepting when playing on would give it more:
    error = playValue − resignValue, else 0; and by declining when
    accepting would: error = resignValue − playValue, else 0.
Errors are ≤ 0, the sign XG writes and the parser stores (src/parsers/xg/
toCanonical.js resignError, takeResignError).

The value of playing on is the caller's. XG records a resignation on the
resigner's turn with the dice rolled, so it is the best play's cubeful
equity for that roll (an engine checker answer's first candidate). Before
the roll it is the cube decision's best equity.

Exports: resignValue(), resignErrors(), RESIGN_LEVEL
*/

import { getME, mwc2eq } from './lib/analysis/met.js'
import { PLAYER } from './lib/parsers/constants.js'

export const RESIGN_LEVEL = Object.freeze({ single: 1, gammon: 2, backgammon: 3 })

/**
 * The value of a resignation to the resigner, on the engine's equity scale.
 *
 * @param {number} level 1 single, 2 gammon, 3 backgammon
 * @param {object} context decodeXgid's context, the resigner on roll: turn, cubeValue, matchLength, scoreBottom, scoreTop, crawford
 * @returns {number} money: −level; match play: the EMG of the resigner's match-winning chance after the opponent wins level × cube points
 */
export function resignValue (level, context) {
  if (!(context.matchLength > 0)) return -level
  const cube = context.cubeValue || 1
  const bottom = context.turn === PLAYER.BOTTOM
  const ci = {
    score0: bottom ? context.scoreBottom : context.scoreTop,
    score1: bottom ? context.scoreTop : context.scoreBottom,
    matchTo: context.matchLength,
    fMove: 0,
    cube,
    crawford: !!context.crawford,
  }
  const mwc = getME(ci.score0, ci.score1, ci.matchTo, 0, level * cube, 1, ci.crawford)
  return mwc2eq(mwc, ci)
}

/**
 * The errors of one resignation.
 *
 * @param {number} playValue the resigner's value of playing on, on the engine's equity scale
 * @param {number} level 1 single, 2 gammon, 3 backgammon
 * @param {object} context decodeXgid's context, the resigner on roll
 * @param {boolean} [accepted] true when the opponent accepted (a resignation that ended the game)
 * @returns {{ resignValue: number, resignError: number, takeResignError: number }} errors ≤ 0
 */
export function resignErrors (playValue, level, context, accepted = true) {
  const value = resignValue(level, context)
  const resignError = Math.min(0, value - playValue)
  const takeResignError = accepted ? Math.min(0, playValue - value) : Math.min(0, value - playValue)
  return { resignValue: value, resignError, takeResignError }
}
