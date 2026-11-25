/*
engine/localGate.js — The local engine's gate phase: which of three buckets a
position falls in for routing between the in-browser engine and the server.

The split is stateless and three-way (local-engine spec § 3.5):
  - 'contact'  — contactPossible: any contact phase (opening, middle game,
                 contact endgame) is one bucket.
  - 'bear-off' — no contact, and either side has every checker home.
  - 'race'     — no contact otherwise.
That is classifyPhase's no-contact branch (analysis/positionTags.js) plus one
bucket for every contact phase, built on the same allHome and contactPossible
primitives, so the two never disagree about where bear-off starts.

The score class is the cell's second axis: money with or without Jacoby,
and match play in the Crawford game, post-Crawford or at any other score.

The benchmark harness (local-engine/harness/) imports this module unchanged
through its Node loader, on purpose: the gate runs and the live router then
slice positions identically by construction.

LOCAL_GATE is the gate literal (local engine integration plan Task 4): one
entry per cell, kind × gate phase × score class, with a value per tier. A
value is a local depth (gnubg's count, reduced search) or 'server'. The start
values are the completeness plan's passing-cell list
(docs/plans/completed/2026-11-12-grebe-completeness.md Task 9 Step 3) and
spec Decision 17 as amended. A cell that fails a later gate run moves back to
the server in one edit here; the `localEngine` flag stays the switch for
everything.

Exports: GATE_PHASE, gatePhase(), SCORE_CLASS, scoreClassOf(), LOCAL_GATE,
SERVER, localDepthFor()
*/

import { PLAYER } from '../parsers/constants.js'
import { contactPossible, allHome } from '../analysis/positionMetrics.js'

export const GATE_PHASE = Object.freeze({
  CONTACT: 'contact',
  RACE: 'race',
  BEAR_OFF: 'bear-off',
})

/**
 * @param {object} position canonical Position
 * @returns {string} one of GATE_PHASE.*
 */
export function gatePhase (position) {
  if (contactPossible(position)) return GATE_PHASE.CONTACT
  if (allHome(position, PLAYER.BOTTOM) || allHome(position, PLAYER.TOP)) return GATE_PHASE.BEAR_OFF
  return GATE_PHASE.RACE
}

export const SCORE_CLASS = Object.freeze({
  MONEY_JACOBY: 'money-jacoby',
  MONEY_NO_JACOBY: 'money-no-jacoby',
  MATCH_CRAWFORD: 'match-crawford',
  MATCH_POST_CRAWFORD: 'match-post-crawford',
  MATCH_OTHER: 'match-other',
})

/**
 * The score class of a decoded XGID context. A 1-away score with the
 * Crawford flag clear is post-Crawford, the way gnubg derives it.
 *
 * @param {object} context decodeXgid's context
 * @returns {string} one of SCORE_CLASS.*
 */
export function scoreClassOf (context) {
  const { matchLength, scoreBottom, scoreTop } = context
  if (matchLength === 0) return context.jacoby ? SCORE_CLASS.MONEY_JACOBY : SCORE_CLASS.MONEY_NO_JACOBY
  if (context.crawford) return SCORE_CLASS.MATCH_CRAWFORD
  if (matchLength - scoreBottom === 1 || matchLength - scoreTop === 1) return SCORE_CLASS.MATCH_POST_CRAWFORD
  return SCORE_CLASS.MATCH_OTHER
}

/** The gate literal's value for a cell the server answers. */
export const SERVER = 'server'

// Checker play: every cell local. Quick in contact and bear-off at 1, race at
// 2 (spec Decision 17 as amended 2026-11-09: race checker play at Quick fails
// at 1 and runs at reduced 2). Race in the Crawford game and post-Crawford
// has fewer than 200 decisions in every set and no verdict; the spec's
// amendment makes checker play local in every phase and score class.
const CHECKER_CONTACT = Object.freeze({ quick: 1, smart: 2 }) // checker gate, xga-* and library: pass at both tiers
const CHECKER_BEAR_OFF = Object.freeze({ quick: 1, smart: 2 }) // checker gate, xga-* and library: pass at both tiers
const CHECKER_RACE = Object.freeze({ quick: 2, smart: 2 }) // checker gate: Smart passes; Quick runs at Smart's depth
const CHECKER_RACE_NO_VERDICT = Object.freeze({ quick: 2, smart: 2 }) // under 200 decisions: the spec's amendment

// The cube: local reduced 2-ply at both tiers. The cube gate passes all 22
// cell-tiers against XG; the two post-Crawford race and bear-off cells pass
// against gnubg 3-ply only (pcg) and are local by the maintainer's choice. Grebe has no
// answer where no double is available, so the Crawford game's cells go to
// the server (integration plan Decision 17).
const CUBE = Object.freeze({ quick: 2, smart: 2 })
const CUBE_GNUBG_ONLY = Object.freeze({ quick: 2, smart: 2 }) // gnubg 3-ply only (pcg), routed by the maintainer's choice
const CUBE_SERVER = Object.freeze({ quick: SERVER, smart: SERVER }) // Decision 17

const cell = (kind, phase, scoreClass) => `${kind}|${phase}|${scoreClass}`

export const LOCAL_GATE = Object.freeze({
  [cell('checker', 'contact', 'match-other')]: CHECKER_CONTACT,
  [cell('checker', 'contact', 'match-crawford')]: CHECKER_CONTACT,
  [cell('checker', 'contact', 'match-post-crawford')]: CHECKER_CONTACT,
  [cell('checker', 'contact', 'money-no-jacoby')]: CHECKER_CONTACT,
  [cell('checker', 'contact', 'money-jacoby')]: CHECKER_CONTACT,
  [cell('checker', 'bear-off', 'match-other')]: CHECKER_BEAR_OFF,
  [cell('checker', 'bear-off', 'match-crawford')]: CHECKER_BEAR_OFF,
  [cell('checker', 'bear-off', 'match-post-crawford')]: CHECKER_BEAR_OFF,
  [cell('checker', 'bear-off', 'money-no-jacoby')]: CHECKER_BEAR_OFF,
  [cell('checker', 'bear-off', 'money-jacoby')]: CHECKER_BEAR_OFF,
  [cell('checker', 'race', 'match-other')]: CHECKER_RACE, // library match-other
  [cell('checker', 'race', 'match-crawford')]: CHECKER_RACE_NO_VERDICT,
  [cell('checker', 'race', 'match-post-crawford')]: CHECKER_RACE_NO_VERDICT,
  [cell('checker', 'race', 'money-no-jacoby')]: CHECKER_RACE, // xga-money
  [cell('checker', 'race', 'money-jacoby')]: CHECKER_RACE, // xga-money-jacoby
  [cell('cube', 'contact', 'match-other')]: CUBE, // cube gate, cubes and xga-match
  [cell('cube', 'contact', 'match-crawford')]: CUBE_SERVER,
  [cell('cube', 'contact', 'match-post-crawford')]: CUBE, // cube gate, xgt-match
  [cell('cube', 'contact', 'money-no-jacoby')]: CUBE, // cube gate, xga-money
  [cell('cube', 'contact', 'money-jacoby')]: CUBE, // cube gate, xga-money-jacoby
  [cell('cube', 'race', 'match-other')]: CUBE, // cube gate, xgt-match
  [cell('cube', 'race', 'match-crawford')]: CUBE_SERVER,
  [cell('cube', 'race', 'match-post-crawford')]: CUBE_GNUBG_ONLY,
  [cell('cube', 'race', 'money-no-jacoby')]: CUBE, // cube gate, xgt-money
  [cell('cube', 'race', 'money-jacoby')]: CUBE, // cube gate, xgt-money-jacoby
  [cell('cube', 'bear-off', 'match-other')]: CUBE, // cube gate, xgt-match
  [cell('cube', 'bear-off', 'match-crawford')]: CUBE_SERVER,
  [cell('cube', 'bear-off', 'match-post-crawford')]: CUBE_GNUBG_ONLY,
  [cell('cube', 'bear-off', 'money-no-jacoby')]: CUBE, // cube gate, xgt-money
  [cell('cube', 'bear-off', 'money-jacoby')]: CUBE, // cube gate, xgt-money-jacoby
})

/**
 * The gate literal's value for one decision.
 *
 * @param {object} args { kind: 'checker' | 'cube', position, context, tier: 'quick' | 'smart' }
 * @returns {number|string} the local depth, or SERVER
 */
export function localDepthFor ({ kind, position, context, tier }) {
  return LOCAL_GATE[cell(kind, gatePhase(position), scoreClassOf(context))][tier]
}
