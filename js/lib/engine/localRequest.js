/*
engine/localRequest.js — The local engine call for one request: what the app
asks Grebe for one checker or cube decision (local engine integration plan
Task 3).

A pure function. It holds no state and imports no Worker code, so the Node
parity check (local-engine/harness/app_parity.check.mjs) runs the same
function the app runs, and proves the app sends the requests the gate
measured. It reuses the release copies of positionAdapter.mjs and
cubeEfficiency.mjs (Decision 1), as selfplay/players/grebe.mjs uses the live
ones.

The call:
  - `op`: 'checker' or 'cube'.
  - `ply`: the local depth from the gate literal (Task 4), gnubg's count,
    reduced search (`fullWidth` 0).
  - `cubeEfficiency`: a cube request takes cubeEfficiencyFor (0.66, or 0.70
    in bear-off); a checker request takes X_CONTACT (0.76), because the
    cube values are not measured for checker play.
  - `levers`: the engine's lever switch for the request. A cube request
    takes its cube method from cubeMethodFor. A checker request sets no
    lever, so it runs at the engine's defaults, as the launch checker
    configs of the gate runs did (local-engine/harness/run_local.mjs
    p1-chk, r2-chk). Every other lever keeps its default.
  - `tableClass`: whether the two-sided bearoff table answers the position
    (inTableClass).
  - `tableWorker`: for a decision in the table's class, the table Worker the
    pool sends it to, whole; else null. The engine keeps one match score's
    table, keyed from the mover's side, and rebuilds it for any other: at
    3-away 2-away, the two sides' turns are two tables. Measured 2026-11-13
    on a desktop, each turn rebuilt it in about 950 ms. So a decision whose
    mover is not behind (and every money decision) goes to Worker 0, and one
    whose mover is behind goes to Worker 1. Within a game the score is fixed,
    so each Worker keeps its table (Decision 7, amended 2026-11-13).

Exports: localRequestFor(), inTableClass(), TABLE_WORKERS
*/

import { decodeXgid } from '../share/xgid.js'
import { posFromXgid } from '../../positionAdapter.mjs'
import { cubeEfficiencyFor, cubeMethodFor, X_CONTACT } from '../../cubeEfficiency.mjs'

const TABLE_CHECKERS = 6

/** The Workers that build the two-sided table: one per side of a match score. */
export const TABLE_WORKERS = 2

/**
 * Whether the engine's two-sided bearoff table answers a root position. It
 * mirrors ts_pair in local-engine/src/bgdb_engine.cpp at the root (the
 * mover may not be empty): each side has 1 to 6 checkers, all in its home
 * board, and nobody is on the bar. local-engine/harness/table_class.check.mjs
 * proves it equal to the engine's own choice.
 *
 * @param {object} pos a bgdb_pos from posFromXgid: me and opp in the mover's numbering
 * @returns {boolean} true when the table answers the position
 */
export function inTableClass (pos) {
  if (pos.meBar || pos.oppBar) return false
  let me = 0
  let opp = 0
  for (let p = 1; p <= 24; p++) {
    if (p > 6 && pos.me[p]) return false
    if (p < 19 && pos.opp[p]) return false
    me += pos.me[p]
    opp += pos.opp[p]
  }
  return me >= 1 && me <= TABLE_CHECKERS && opp >= 1 && opp <= TABLE_CHECKERS
}

/**
 * @param {object} request { xgid, kind: 'checker' | 'cube', ply }: ply is the local depth
 * @returns {object} { op, xgid, ply, cubeEfficiency, levers, tableClass, tableWorker }
 */
export function localRequestFor ({ xgid, kind, ply }) {
  const { position } = decodeXgid(xgid)
  const cubeEfficiency = kind === 'cube' ? cubeEfficiencyFor(position) : X_CONTACT
  const { pos } = posFromXgid(xgid, { cubeEfficiency })
  const tableClass = inTableClass(pos)
  return {
    op: kind,
    xgid,
    ply,
    cubeEfficiency,
    levers: kind === 'cube' ? { cube: cubeMethodFor(position) } : {},
    tableClass,
    tableWorker: tableClass ? (pos.meAway > pos.oppAway ? 1 : 0) : null,
  }
}
