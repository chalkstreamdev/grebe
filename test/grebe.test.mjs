/*
test/grebe.test.mjs — Grebe's public suite: the API through this tree, in
plain Node, with no build step and no loader.

Run from the repo root: node --test test/*.test.mjs

The golden answers (golden-answers.json) are 50 checker and 50 cube
decisions at both tiers. They were recorded from the engine release that
BackgammonDB ships, after a parity run proved this tree's answers equal the
app's request path bit for bit. Every answer here must equal its record
exactly.
*/

import { test, before, after } from 'node:test'
import assert from 'node:assert/strict'
import { createHash } from 'node:crypto'
import { readFileSync } from 'node:fs'
import createModule from '../dist/bgdb-engine.mjs'
import { createEngine } from '../js/engine.mjs'
import { GREBE_TIERS, ENGINE_VERSION, tableSlot } from '../js/grebe.mjs'
import { loadGrebeNode } from '../js/node.mjs'
import { LOCAL_GATE, SERVER } from '../js/lib/engine/localGate.js'
import { localRequestFor } from '../js/lib/engine/localRequest.js'

const ROOT = new URL('../', import.meta.url)
const read = path => readFileSync(new URL(path, ROOT))

const OPENING_31 = 'XGID=-b----E-C---eE---c-e----B-:0:0:1:31:0:0:0:0:10'
const OPENING_31_TOP = 'XGID=-b----E-C---eE---c-e----B-:0:0:-1:31:0:0:0:0:10'
const OPENING_CUBE = 'XGID=-b----E-C---eE---c-e----B-:0:0:1:00:0:0:0:0:10'
const RACE_65 = 'XGID=------CCCCC----ccccc------:0:0:1:65:0:0:0:0:10'
const CRAWFORD_CUBE = 'XGID=-b----E-C---eE---c-e----B-:0:0:1:00:4:2:1:5:10'
const OWNED_CUBE = 'XGID=-b----E-C---eE---c-e----B-:1:-1:1:00:0:0:0:0:10'
const MATCH_CUBE = 'XGID=-b----E-C---eE---c-e----B-:0:0:1:00:2:3:0:7:10'
const HIT_ON_THE_WAY = 'XGID=-b----EaC---dE---c-e----B-:0:0:1:65:0:0:0:0:10'
const BEAR_OFF_BEHIND = 'XGID=--C--------------------c--:0:0:1:21:1:3:0:5:10'
const BEAR_OFF_AHEAD = 'XGID=--C--------------------c--:0:0:1:21:3:1:0:5:10'

const keyOf = move => move.map(([from, to]) => `${from}>${to}`).sort().join(',')

let grebe
let raw

before(async () => {
  grebe = await loadGrebeNode()
  raw = await createEngine({
    createModule,
    weights: read('data/puretd-prob5-512-512-256-256.bin'),
    bearoff: read('data/bearoff-os6-u16.bin'),
  })
})

after(() => {
  grebe.close()
  raw.close()
})

test('the engine files match dist/manifest.json, and the version matches the API', () => {
  const manifest = JSON.parse(read('dist/manifest.json'))
  assert.equal(manifest.engineVersion, ENGINE_VERSION)
  assert.equal(grebe.engineVersion, ENGINE_VERSION)
  for (const [path, sum] of Object.entries(manifest.files)) {
    assert.equal(createHash('sha256').update(read(path)).digest('hex'), sum, path)
  }
})

test('the opening 3-1 plays 8/5 6/5 at Quick, for either player on roll', () => {
  for (const xgid of [OPENING_31, OPENING_31_TOP]) {
    const answer = grebe.analyze(xgid)
    assert.equal(answer.kind, 'checker')
    assert.equal(answer.ply, 1)
    assert.equal(answer.candidates.length, 8)
    assert.equal(keyOf(answer.candidates[0].move), '6>5,8>5')
  }
})

test('the opening 3-1 plays 8/5 6/5 at Smart, at reduced 2-ply', () => {
  const answer = grebe.analyze(OPENING_31, { tier: 'smart' })
  assert.equal(answer.ply, 2)
  assert.equal(keyOf(answer.candidates[0].move), '6>5,8>5')
})

test('Quick searches a race at 2-ply', () => {
  assert.equal(grebe.analyze(RACE_65).ply, 2)
})

test('a played play below the cut is added, searched at the tier\'s depth', () => {
  const call = localRequestFor({ xgid: OPENING_31, kind: 'checker', ply: 2 })
  raw.setOptions({ ...call.levers, bearoffTs: 0 })
  const twelfth = raw.evalCheckerPart(OPENING_31, 2, 12, 13, { cubeEfficiency: call.cubeEfficiency }).candidates[12]
  const answer = grebe.analyze(OPENING_31, { tier: 'smart', played: twelfth.move })
  assert.equal(answer.candidates.length, 9)
  assert.ok(answer.candidates.some(c => c.cubefulEquity === twelfth.cubefulEquity))
})

test('a checker that hits on the way keeps its two hops', () => {
  const keys = grebe.analyze(HIT_ON_THE_WAY, { played: [[13, 7], [7, 2]] }).candidates.map(c => keyOf(c.move))
  assert.ok(keys.includes('13>7,7>2'))
  assert.ok(keys.includes('13>2'))
})

test('a centered cube answers one of the four verdicts', () => {
  const answer = grebe.analyze(OPENING_CUBE)
  assert.equal(answer.doubleAvailable, true)
  assert.ok(['no-double', 'double-take', 'double-pass', 'too-good'].includes(answer.verdict))
})

test('no double is available in the Crawford game or when the opponent owns the cube', () => {
  assert.deepEqual(grebe.analyze(CRAWFORD_CUBE), { engine: 'grebe', engineVersion: ENGINE_VERSION, kind: 'cube', tier: 'quick', ply: 2, doubleAvailable: false })
  assert.equal(grebe.analyze(OWNED_CUBE).doubleAvailable, false)
})

test('the tier table equals the shipped gate literal in every local cell', () => {
  for (const [cell, depths] of Object.entries(LOCAL_GATE)) {
    const [kind, phase] = cell.split('|')
    for (const tier of ['quick', 'smart']) {
      if (depths[tier] !== SERVER) assert.equal(GREBE_TIERS[tier][kind][phase], depths[tier], `${tier} ${cell}`)
    }
  }
})

test('resignations: a money gammon is −2, a match single −1, and before the roll with no double the call throws', () => {
  const gammon = grebe.resignValue(OPENING_31, 'gammon')
  assert.equal(gammon.resignValue, -2)
  assert.equal(gammon.playValue, grebe.analyze(OPENING_31).candidates[0].cubefulEquity)
  assert.ok(Math.abs(grebe.resignValue(MATCH_CUBE, 'single').resignValue + 1) < 1e-12)
  assert.throws(() => grebe.resignValue(CRAWFORD_CUBE, 'single'), /dice rolled/)
})

test('the table slot names one engine per side of a match bear-off', () => {
  assert.equal(tableSlot(BEAR_OFF_BEHIND), 1)
  assert.equal(tableSlot(BEAR_OFF_AHEAD), 0)
  assert.equal(tableSlot(OPENING_31), null)
})

test('the API module imports no Node built-in', () => {
  assert.doesNotMatch(read('js/grebe.mjs').toString(), /from 'node:/)
})

test('every golden answer is reproduced exactly', () => {
  const golden = JSON.parse(read('test/golden-answers.json'))
  assert.ok(golden.length >= 200)

  // As JSON text: a number prints as its shortest exact form, so equal text
  // is equal bits, and -0 (which JSON cannot hold) compares equal to 0.
  for (const { xgid, tier, answer } of golden) {
    assert.equal(JSON.stringify(grebe.analyze(xgid, { tier })), JSON.stringify(answer), `${tier} ${xgid}`)
  }
})
