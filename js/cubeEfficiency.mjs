/*
local-engine/js/cubeEfficiency.mjs — The cube method and Janowski's cube
efficiency x for one cube decision, by position class (2026-11-09; bear-off
2026-11-11; the leaf method 2026-11-12).

The engine takes x as an input of every request (bgdb_pos.cube_efficiency),
and the cube method as a lever (engine.setOptions cube; src/bgdb_engine.h
BGDB_CUBE_*). A cube request takes both from here:
  - contact and race: the leaf method (BGDB_CUBE_LEAF, 3) with x 0.66;
  - bear-off: the full recursion (BGDB_CUBE_FULL, 2) with x 0.70.

Adopted (spec Decision 17, amended, agreed with the maintainer):
  - The leaf method with x 0.66 in contact and race (2026-11-12, Grebe
    completeness plan Task 6b). The full recursion valued every leaf by
    Janowski's no-double formula alone, so a leaf where the player on roll
    should cash could be valued under the cash, and Grebe doubled positions
    too good to double. The leaf method makes the cube decision at the
    leaves too. Its x was cross-fitted on xga-match and xgt-match: both
    halves chose 0.66, and on cubes it cuts the loss per close decision
    from 0.00062 to 0.00041 against XG, and from 0.00060 to 0.00040 against
    gnubg 3-ply. Contact money play improves under both judges too. It
    replaces the class values tuned for the old leaves: 0.76, 0.82 for the
    centered Jacoby cube in contact money play (2026-11-09), and 0.80 for
    the trailer's centered contact match cube (2026-11-11). Those had
    compensated for the leaf defect, and under the leaf method one value
    beats them.
  - Bear-off keeps the full recursion with 0.70 (2026-11-11, completeness
    plan Task 4). Under the leaf method bear-off lost more against gnubg
    3-ply at every swept x from 0.60 to 0.72. A bear-off with at most six
    checkers a side, all home, is answered from the two-sided table and
    uses neither.

For cube decisions only. Checker play's cubeful equity also reads x, and
the values here are not measured for checker play, so a checker request
keeps 0.76 (X_CONTACT); the cube method does not change checker play.

The classes are the gate's (src/engine/localGate.js gatePhase), so the
router and this function agree on where a race starts.

Exports: cubeEfficiencyFor(), cubeMethodFor(), X_CONTACT, CUBE_METHOD
*/

import { gatePhase, GATE_PHASE } from './lib/engine/localGate.js'

export const X_CONTACT = 0.76
const X_CUBE = 0.66
const X_BEAR_OFF = 0.70

// The engine's cube methods this rule uses (src/bgdb_engine.h BGDB_CUBE_*).
export const CUBE_METHOD = Object.freeze({ FULL: 2, LEAF: 3 })

/**
 * @param {object} position canonical Position (decodeXgid)
 * @returns {number} the cube efficiency for a cube decision in this position
 */
export function cubeEfficiencyFor (position) {
  return gatePhase(position) === GATE_PHASE.BEAR_OFF ? X_BEAR_OFF : X_CUBE
}

/**
 * @param {object} position canonical Position (decodeXgid)
 * @returns {number} the engine's cube method for a cube decision in this position (CUBE_METHOD)
 */
export function cubeMethodFor (position) {
  return gatePhase(position) === GATE_PHASE.BEAR_OFF ? CUBE_METHOD.FULL : CUBE_METHOD.LEAF
}
