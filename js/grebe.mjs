/*
local-engine/js/grebe.mjs — Grebe's public API: one engine that answers a
checker or cube decision the way BackgammonDB answers it in the browser
(Grebe release plan Task 1, Decisions 4, 5 and 12).

createGrebe wraps the release engine (release/engine.mjs) and applies the
rule the app ships:
  - The tier sets the search depth per decision kind and gate phase
    (GREBE_TIERS). It equals the local cells of the app's gate literal
    (src/engine/localGate.js LOCAL_GATE), and a test keeps the two equal.
    Quick plays checkers at 1-ply in contact and bear-off and at reduced
    2-ply in a race; Smart plays checkers at reduced 2-ply everywhere; the
    cube runs at reduced 2-ply in both tiers.
  - Each request comes from the app's own localRequestFor
    (src/engine/localRequest.js): the cube efficiency x and the cube method
    per position, no lever for a checker request, and the two-sided
    bearoff table only for a decision in its class.
  - A checker answer carries the top ROOT_FILTER (8) plays by the 0-ply
    prescan, each searched at the tier's depth, best first. A `played` play
    that ranks below the cut is added, searched at its own prescan rank by
    one more call, as the app's localClient.js does. A `played` move that is
    not a legal play is left out. A roll with no legal play answers with no
    candidates.
  - Moves are in gnubg's notation, spelled as localClient.js moveKey spells
    them: the hits are marked, then each checker's hops are collapsed
    (src/parsers/moveDisplay.js collapseTransitoryMoves). A checker that
    hits on the way keeps its two hops. A move is a list of [from, to]
    pairs in the mover's numbering, where 25 is the bar and 0 is off.
    `played` takes the same form; one hop per die is accepted too.
  - Where no double is available (the Crawford game, or the opponent owns
    the cube), a cube answer says so and carries no figures (Decision 5).
  - `ply` is gnubg's count, where 0 is the bare net (Decision 12). XG
    counts one more, so Quick's 1-ply checker search is XG's 2-ply.

One engine per thread: the C engine holds scratch buffers. For parallel
work, run one Grebe per Worker or worker_thread:

  // worker.mjs
  import { loadGrebe } from '@backgammondb/grebe'
  const grebe = await loadGrebe({ baseUrl: '/grebe/' })
  self.onmessage = ({ data }) => self.postMessage(grebe.analyze(data.xgid, { tier: data.tier }))

The two-sided bearoff table holds one match score, keyed from the mover's
side, and the engine rebuilds it when the other side is on roll: about
950 ms on a desktop (measured 2026-11-13). One engine therefore rebuilds it
at every turn of a match bear-off in the table's class. BackgammonDB keeps
two engines for that class, one per side; tableSlot names the engine a
decision goes to.

loadGrebe here and loadGrebeNode in node.mjs are the only code that knows
the package's file names (GREBE_FILES). This module imports no Node
built-in, so a browser or a bundler loads it as it is.

Exports: createGrebe(), loadGrebe(), tableSlot(), GREBE_TIERS, GREBE_FILES,
ENGINE_VERSION
*/

import { createEngine } from './engine.mjs'
import { ROOT_FILTER } from './rootSplit.mjs'
import { resignValue as resignValueOf, RESIGN_LEVEL } from './resign.mjs'
import { decodeXgid } from './lib/share/xgid.js'
import { PLAYER } from './lib/parsers/constants.js'
import { annotateHits } from './lib/parsers/position.js'
import { collapseTransitoryMoves } from './lib/parsers/moveDisplay.js'
import { gatePhase, GATE_PHASE } from './lib/engine/localGate.js'
import { localRequestFor } from './lib/engine/localRequest.js'

/** The WASM build's and the weights' sha256 prefixes (release/manifest.json). */
export const ENGINE_VERSION = 'grebe-483a344b-d6bd25f1'

/** The package's files, by path from its root. */
export const GREBE_FILES = Object.freeze({
  loader: 'dist/bgdb-engine.mjs',
  wasm: 'dist/bgdb-engine.wasm',
  weights: 'data/puretd-prob5-512-512-256-256.bin',
  bearoff: 'data/bearoff-os6-u16.bin',
})

const { CONTACT, RACE, BEAR_OFF } = GATE_PHASE

const depths = (checker, cube) => Object.freeze({ checker: Object.freeze(checker), cube: Object.freeze(cube) })

/** The search depth per tier, decision kind and gate phase, in gnubg's count. */
export const GREBE_TIERS = Object.freeze({
  quick: depths({ [CONTACT]: 1, [RACE]: 2, [BEAR_OFF]: 1 }, { [CONTACT]: 2, [RACE]: 2, [BEAR_OFF]: 2 }),
  smart: depths({ [CONTACT]: 2, [RACE]: 2, [BEAR_OFF]: 2 }, { [CONTACT]: 2, [RACE]: 2, [BEAR_OFF]: 2 }),
})

/**
 * Which engine of a pair answers a decision in the two-sided table's
 * class: 1 when the mover is behind in a match, else 0.
 *
 * @param {string} xgid the position
 * @returns {number|null} 0 or 1 in the table's class; null outside it
 */
export function tableSlot (xgid) {
  return localRequestFor({ xgid, kind: 'checker', ply: 0 }).tableWorker
}

// A move in gnubg's notation, and a key that every spelling of one play
// shares (localClient.js moveKey). n ↔ 25 − n maps the mover's numbering
// to the canonical slots and back.
function spell (pairs, mover, points) {
  const flip = mover === PLAYER.BOTTOM ? n => n : n => 25 - n
  const moves = pairs.map(([from, to]) => ({ from: flip(from), to: flip(to), hit: false }))
  annotateHits(moves, points, mover)
  const move = collapseTransitoryMoves(moves).map(m => [flip(m.from), flip(m.to)])
  return { move, key: move.map(([from, to]) => `${from}>${to}`).sort().join(',') }
}

function answerPlay ({ move, play }) {
  return {
    move,
    probabilities: play.probabilities,
    cubelessEquity: play.cubelessEquity,
    cubefulEquity: play.cubefulEquity,
  }
}

/**
 * Starts one engine from the package's files.
 *
 * @param {object} args { createModule, weights, bearoff, wasmBinary }: createModule is the
 *   loader's default export (dist/bgdb-engine.mjs); weights and bearoff are the two data
 *   files as ArrayBuffer or Uint8Array; wasmBinary is optional where the loader can find
 *   dist/bgdb-engine.wasm itself
 * @returns {Promise<object>} the engine: analyze, resignValue, engineVersion, close
 */
export async function createGrebe ({ createModule, weights, bearoff, wasmBinary = undefined }) {
  const engine = await createEngine({ createModule, weights, bearoff, wasmBinary })

  function prepare (xgid, decoded, kind, tier) {
    const tierDepths = GREBE_TIERS[tier]
    if (!tierDepths) throw new Error(`Grebe: unknown tier '${tier}', expected 'quick' or 'smart'`)
    const ply = tierDepths[kind][gatePhase(decoded.position)]
    const request = localRequestFor({ xgid, kind, ply })
    engine.setOptions({ ...request.levers, bearoffTs: request.tableClass ? 1 : 0 })
    return { ply, options: { cubeEfficiency: request.cubeEfficiency } }
  }

  const stamp = (kind, tier, ply) => ({ engine: 'grebe', engineVersion: ENGINE_VERSION, kind, tier, ply })

  function checker (xgid, decoded, tier, played) {
    const { ply, options } = prepare(xgid, decoded, 'checker', tier)
    const mover = decoded.context.turn
    const points = decoded.position.points
    const spelled = engine.evalChecker(xgid, ply, options).candidates
      .map(play => ({ play, ...spell(play.move, mover, points) }))
    const keep = Math.min(ROOT_FILTER, spelled.length)
    const candidates = spelled.slice(0, keep).map(answerPlay)
    if (played?.length) {
      const wanted = spell(played, mover, points).key
      const rank = spelled.findIndex((s, k) => k >= keep && s.key === wanted)
      if (rank >= 0) {

        // The plays past the cut are in prescan order, so the index is the
        // play's prescan rank. At ply 0 the prescan is the requested depth.
        const play = ply > 0 ? engine.evalCheckerPart(xgid, ply, rank, rank + 1, options).candidates[rank] : spelled[rank].play
        candidates.push(answerPlay({ move: spelled[rank].move, play }))
        candidates.sort((a, b) => b.cubefulEquity - a.cubefulEquity)
      }
    }
    return { ...stamp('checker', tier, ply), candidates }
  }

  function cube (xgid, decoded, tier) {
    const { ply, options } = prepare(xgid, decoded, 'cube', tier)
    const result = engine.evalCube(xgid, ply, options)
    if (!result) return { ...stamp('cube', tier, ply), doubleAvailable: false }
    const { probabilities, equities, verdict } = result
    return { ...stamp('cube', tier, ply), doubleAvailable: true, probabilities, equities, verdict }
  }

  return {
    engineVersion: ENGINE_VERSION,

    /**
     * One decision. Dice in the XGID make it a checker decision; dice 00 make
     * it the cube decision of the player on roll.
     *
     * @param {string} xgid the position, "XGID=" prefix optional
     * @param {object} [args] { tier: 'quick' (default) or 'smart', played: a move as the answers spell it }
     * @returns {object} a checker answer { engine, engineVersion, kind: 'checker', tier, ply, candidates:
     *   [{ move, probabilities, cubelessEquity, cubefulEquity }] }, or a cube answer { engine,
     *   engineVersion, kind: 'cube', tier, ply, doubleAvailable, probabilities, equities: { noDouble,
     *   doubleTake, doublePass }, verdict: 'no-double' | 'double-take' | 'double-pass' | 'too-good' }
     */
    analyze (xgid, { tier = 'quick', played = null } = {}) {
      const decoded = decodeXgid(xgid)
      return decoded.context.dice ? checker(xgid, decoded, tier, played) : cube(xgid, decoded, tier)
    },

    /**
     * A resignation by the player on roll, against the value of playing on,
     * both for the resigner on the engine's equity scale. Resigning is right
     * when resignValue ≥ playValue; the opponent should accept when
     * resignValue ≤ playValue. With dice in the XGID, playing on is worth the
     * best play; before the roll, the cube decision's best action. Before the
     * roll where no double is available, there is no cube decision to value,
     * so the call throws: pass the XGID with the dice rolled.
     *
     * @param {string} xgid the position, the resigner on roll
     * @param {string} level 'single', 'gammon' or 'backgammon'
     * @param {object} [args] { tier: 'quick' (default) or 'smart' }
     * @returns {object} { engine, engineVersion, kind: 'resign', tier, ply, level, resignValue, playValue }
     */
    resignValue (xgid, level, { tier = 'quick' } = {}) {
      const levelValue = RESIGN_LEVEL[level]
      if (!levelValue) throw new Error(`Grebe: unknown resignation level '${level}', expected 'single', 'gammon' or 'backgammon'`)
      const decoded = decodeXgid(xgid)
      let answer
      let playValue
      if (decoded.context.dice) {
        answer = checker(xgid, decoded, tier, null)
        if (!answer.candidates.length) throw new Error('Grebe: the roll has no legal play, so playing on has no value to compare')
        playValue = answer.candidates[0].cubefulEquity
      } else {
        answer = cube(xgid, decoded, tier)
        if (!answer.doubleAvailable) throw new Error('Grebe: no cube decision exists before this roll; pass the XGID with the dice rolled')
        const e = answer.equities
        playValue = Math.max(e.noDouble, Math.min(e.doubleTake, e.doublePass))
      }
      return {
        ...stamp('resign', tier, answer.ply),
        level,
        resignValue: resignValueOf(levelValue, decoded.context),
        playValue,
      }
    },

    /** @returns {void} frees the engine's memory; the object answers nothing after it */
    close () {
      engine.close()
    },
  }
}

/**
 * Loads the package's files from where they are served and starts one
 * engine. In a browser, a relative baseUrl resolves against the page.
 *
 * @param {object} args { baseUrl }: the URL that the package's dist/ and data/ folders are served under
 * @returns {Promise<object>} createGrebe's engine
 */
export async function loadGrebe ({ baseUrl }) {
  const root = String(baseUrl).endsWith('/') ? String(baseUrl) : `${baseUrl}/`
  const base = new URL(root, globalThis.location?.href)
  const url = name => new URL(GREBE_FILES[name], base).href
  const bytes = async (name) => {
    const response = await fetch(url(name))
    if (!response.ok) throw new Error(`Grebe: ${url(name)} answered ${response.status}`)
    return response.arrayBuffer()
  }
  const [{ default: createModule }, wasmBinary, weights, bearoff] = await Promise.all([
    import(/* @vite-ignore */ url('loader')),
    bytes('wasm'),
    bytes('weights'),
    bytes('bearoff'),
  ])
  return createGrebe({ createModule, weights, bearoff, wasmBinary })
}
