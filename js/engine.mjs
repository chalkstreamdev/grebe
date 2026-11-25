/*
local-engine/js/engine.mjs — The JS wrapper over the WASM build of the local
engine (bgdb-engine.mjs + .wasm).

Used by the benchmark harness in Node, by the browser timing page, and by the
app's worker (src/engine/localWorker.js), which imports the pinned copy in
release/ (local engine integration plan Decision 1). It takes the net and the
bearoff table as buffers (Node: fs reads; browser: fetched ArrayBuffers),
because WASM has no filesystem worth using.

The Emscripten module factory is an argument, not an import, so each caller
picks its build: the harness and the timing page pass build/'s loader, and
the app passes release/'s. This file then imports nothing outside its own
folder, and the copy in release/ runs unchanged.

Struct layout is read from the module once at load (bgdb_layout in
src/wasm_glue.cpp), so the JS side never hard-codes C offsets. Memory views
are re-read on every access, because ALLOW_MEMORY_GROWTH replaces the heap
buffer when memory grows.

One engine per thread: the C engine holds scratch buffers. The harness runs
one per worker_thread.

Exports: createEngine()
*/

import { posFromXgid, probabilitiesFrom } from './positionAdapter.mjs'

/**
 * @param {object} args { createModule: the bgdb-engine.mjs default export, weights: ArrayBuffer|Uint8Array, bearoff?: ArrayBuffer|Uint8Array, wasmBinary?: ArrayBuffer }
 * @returns {Promise<object>} the engine: evalChecker, evalCheckerPart, evalCube, bestPlay0, the *Pos variants, setBearoff and setOptions
 */
export async function createEngine ({ createModule, weights, bearoff = null, wasmBinary = undefined }) {
  const M = await createModule(wasmBinary ? { wasmBinary } : {})
  const L = readLayout(M)

  const posPtr = M._malloc(L.pos.size)
  const checkerPtr = M._malloc(L.checker.size)
  const cubePtr = M._malloc(L.cube.size)

  const handle = withBuffer(M, weights, (ptr, len) => M._bgdb_open(ptr, len))
  if (!handle) throw new Error('bgdb_open failed: not a prob5 perspective196 BGNV export')
  if (bearoff) setBearoff(bearoff)

  function setBearoff (buf) {
    const rc = buf ? withBuffer(M, buf, (ptr, len) => M._bgdb_set_bearoff(handle, ptr, len)) : M._bgdb_set_bearoff(handle, 0, 0)
    if (rc !== 0) throw new Error('bgdb_set_bearoff failed')
  }

  /**
   * The lever switch (bgdb_set_options in src/bgdb_engine.h). A lever left
   * out takes its default. `cube` is the cube method: 0 the root method,
   * 1 the horizon, 2 the full recursion (src/search_cube.hpp), the default,
   * 3 the full recursion with the cube decision at the leaves too.
   * `bearoffTs` turns the two-sided bearoff table on (1, the default) or
   * off (0; bgdb_set_bearoff_ts in src/bgdb_engine.h). `checker` is the
   * checker method of a search at ply >= 1 (bgdb_set_checker_method,
   * BGDB_CHECKER_*): 0 the root method, 1 the horizon, 2 the horizon with
   * the opponent's cube decision at the play, 3 the full recursion, 4 the
   * full recursion with the cube decision at the leaves, the default since
   * 2026-11-12.
   *
   * @returns {void}
   */
  function setOptions ({ simd = 1, sparse = 1, batch = 1, tile = 4, cube = 2, bearoffTs = 1, checker = 4 } = {}) {
    if (M._bgdb_set_options(handle, simd, sparse, batch, tile, cube) !== 0) throw new Error('bgdb_set_options: a lever is out of range, or the cube method is not built')
    if (M._bgdb_set_bearoff_ts(handle, bearoffTs) !== 0) throw new Error('bgdb_set_bearoff_ts: bearoffTs must be 0 or 1')
    if (M._bgdb_set_checker_method(handle, checker) !== 0) throw new Error('bgdb_set_checker_method: checker must be 0 to 4')
  }

  function writePos (pos) {
    const u8 = M.HEAPU8
    const dv = new DataView(u8.buffer)
    u8.fill(0, posPtr, posPtr + L.pos.size)
    for (let i = 0; i < 25; i++) {
      u8[posPtr + L.pos.me + i] = pos.me[i]
      u8[posPtr + L.pos.opp + i] = pos.opp[i]
    }
    u8[posPtr + L.pos.meBar] = pos.meBar ?? 0
    u8[posPtr + L.pos.oppBar] = pos.oppBar ?? 0
    dv.setInt32(posPtr + L.pos.cubeValue, pos.cubeValue ?? 1, true)
    dv.setInt32(posPtr + L.pos.cubeOwner, pos.cubeOwner ?? 0, true)
    dv.setInt32(posPtr + L.pos.meAway, pos.meAway ?? 0, true)
    dv.setInt32(posPtr + L.pos.oppAway, pos.oppAway ?? 0, true)
    dv.setInt32(posPtr + L.pos.crawford, pos.crawford ?? 0, true)
    dv.setInt32(posPtr + L.pos.jacoby, pos.jacoby ?? 0, true)
    dv.setFloat32(posPtr + L.pos.cubeEfficiency, pos.cubeEfficiency ?? 0, true)
  }

  function readPlay (dv, u8, base) {
    const nmoves = dv.getInt32(base + L.play.nmoves, true)
    const move = []
    for (let m = 0; m < nmoves; m++) {
      move.push([u8[base + L.play.moves + m * 2], u8[base + L.play.moves + m * 2 + 1]])
    }
    let successor = ''
    for (let k = 0; k < 26; k++) successor += String.fromCharCode(u8[base + L.play.successor + k])
    const probs = []
    for (let k = 0; k < 5; k++) probs.push(dv.getFloat32(base + L.play.probs + 4 * k, true))
    return {
      move,
      successor,
      probabilities: probabilitiesFrom(probs),
      cubelessEquity: dv.getFloat32(base + L.play.cubeless, true),
      cubefulEquity: dv.getFloat32(base + L.play.cubeful, true),
      evalPly: dv.getInt32(base + L.play.evalPly, true),
    }
  }

  function readChecker (count) {
    const u8 = M.HEAPU8
    const dv = new DataView(u8.buffer)
    const n = count ?? dv.getInt32(checkerPtr + L.checker.nplays, true)
    const candidates = []
    for (let i = 0; i < n; i++) candidates.push(readPlay(dv, u8, checkerPtr + L.checker.plays + i * L.play.size))
    return { candidates, leafCalls: Number(dv.getBigUint64(checkerPtr + L.checker.leafCalls, true)) }
  }

  /** @returns {object} { candidates, leafCalls } */
  function evalCheckerPos (pos, dice, ply, { fullWidth = false } = {}) {
    writePos(pos)
    const rc = M._bgdb_eval_checker(handle, posPtr, dice[0], dice[1], ply, fullWidth ? 1 : 0, checkerPtr)
    if (rc !== 0) throw new Error(`bgdb_eval_checker failed (${rc})`)
    return readChecker()
  }

  /**
   * One part of a checker decision split by root candidate (js/rootSplit.mjs):
   * only the prescan ranks rankLo .. rankHi − 1 are searched at `ply`.
   *
   * @returns {object} { candidates, leafCalls }, every play in prescan order
   */
  function evalCheckerPartPos (pos, dice, ply, rankLo, rankHi, { fullWidth = false } = {}) {
    writePos(pos)
    const rc = M._bgdb_eval_checker_part(handle, posPtr, dice[0], dice[1], ply, fullWidth ? 1 : 0, rankLo, rankHi, checkerPtr)
    if (rc !== 0) throw new Error(`bgdb_eval_checker_part failed (${rc})`)
    return readChecker()
  }

  /** @returns {object|null} { probabilities, equities, verdict, leafCalls }, null when no double is available */
  function evalCubePos (pos, ply, { fullWidth = false } = {}) {
    writePos(pos)
    const rc = M._bgdb_eval_cube(handle, posPtr, ply, fullWidth ? 1 : 0, cubePtr)
    if (rc === -3) return null
    if (rc !== 0) throw new Error(`bgdb_eval_cube failed (${rc})`)
    const u8 = M.HEAPU8
    const dv = new DataView(u8.buffer)
    const probs = []
    for (let k = 0; k < 5; k++) probs.push(dv.getFloat32(cubePtr + L.cube.probs + 4 * k, true))
    let verdict = ''
    for (let k = cubePtr + L.cube.verdict; u8[k]; k++) verdict += String.fromCharCode(u8[k])
    return {
      probabilities: probabilitiesFrom(probs),
      equities: {
        noDouble: dv.getFloat32(cubePtr + L.cube.noDouble, true),
        doubleTake: dv.getFloat32(cubePtr + L.cube.doubleTake, true),
        doublePass: dv.getFloat32(cubePtr + L.cube.doublePass, true),
      },
      verdict,
      leafCalls: Number(dv.getBigUint64(cubePtr + L.cube.leafCalls, true)),
    }
  }

  /** @returns {object|null} the 0-ply best play for one roll, null on a dance */
  function bestPlay0Pos (pos, dice) {
    writePos(pos)
    const rc = M._bgdb_best_play_0ply(handle, posPtr, dice[0], dice[1], checkerPtr)
    return rc < 0 ? null : readChecker(1).candidates[0]
  }

  /** @returns {object} the five probabilities at 0-ply, on-roll side to roll */
  function eval0Pos (pos) {
    writePos(pos)
    const out = M._malloc(20)
    M._bgdb_eval_0ply(handle, posPtr, out)
    const dv = new DataView(M.HEAPU8.buffer)
    const probs = []
    for (let k = 0; k < 5; k++) probs.push(dv.getFloat32(out + 4 * k, true))
    M._free(out)
    return probabilitiesFrom(probs)
  }

  return {
    setBearoff,
    setOptions,
    evalCheckerPos,
    evalCheckerPartPos,
    evalCubePos,
    bestPlay0Pos,
    eval0Pos,

    /** @returns {object} checker candidates for the XGID's dice */
    evalChecker (xgid, ply, options = {}) {
      const { pos, dice } = posFromXgid(xgid, options)
      if (!dice) throw new Error('evalChecker: the XGID has no dice')
      return evalCheckerPos(pos, dice, ply, options)
    },

    /** @returns {object} one part of the checker decision for the XGID's dice, plays in prescan order */
    evalCheckerPart (xgid, ply, rankLo, rankHi, options = {}) {
      const { pos, dice } = posFromXgid(xgid, options)
      if (!dice) throw new Error('evalCheckerPart: the XGID has no dice')
      return evalCheckerPartPos(pos, dice, ply, rankLo, rankHi, options)
    },

    /** @returns {object|null} the cube decision for the XGID's player on roll */
    evalCube (xgid, ply, options = {}) {
      return evalCubePos(posFromXgid(xgid, options).pos, ply, options)
    },

    /** @returns {object|null} the 0-ply best play for `roll` */
    bestPlay0 (xgid, roll, options = {}) {
      return bestPlay0Pos(posFromXgid(xgid, options).pos, roll)
    },

    close () {
      M._bgdb_close(handle)
      M._free(posPtr)
      M._free(checkerPtr)
      M._free(cubePtr)
    },
  }
}

function withBuffer (M, buf, fn) {
  const bytes = buf instanceof Uint8Array ? buf : new Uint8Array(buf)
  const ptr = M._malloc(bytes.length)
  M.HEAPU8.set(bytes, ptr)
  try {
    return fn(ptr, bytes.length)
  } finally {
    M._free(ptr)
  }
}

function readLayout (M) {
  const out = M._malloc(4 * 64)
  const n = M._bgdb_layout(out)
  const v = Array.from(new Int32Array(M.HEAPU8.buffer, out, n))
  M._free(out)
  const [
    posSize, me, opp, meBar, oppBar, meOff, oppOff, cubeValue, cubeOwner, meAway, oppAway, crawford, jacoby, cubeEfficiency,
    playSize, nmoves, moves, successor, probs, cubeless, cubeful, evalPly,
    checkerSize, nplays, plays, checkerLeaf,
    cubeSize, cubeProbs, noDouble, doubleTake, doublePass, verdict, cubeLeaf,
  ] = v
  return {
    pos: { size: posSize, me, opp, meBar, oppBar, meOff, oppOff, cubeValue, cubeOwner, meAway, oppAway, crawford, jacoby, cubeEfficiency },
    play: { size: playSize, nmoves, moves, successor, probs, cubeless, cubeful, evalPly },
    checker: { size: checkerSize, nplays, plays, leafCalls: checkerLeaf },
    cube: { size: cubeSize, probs: cubeProbs, noDouble, doubleTake, doublePass, verdict, leafCalls: cubeLeaf },
  }
}
