// Grebe in Node: node examples/node.mjs, from this repo or from a folder
// where @backgammondb/grebe is installed.
import { loadGrebeNode } from '@backgammondb/grebe/node'

// 25 is the bar and 0 is off, in the mover's numbering.
const spell = move => move.map(([from, to]) => `${from === 25 ? 'bar' : from}/${to === 0 ? 'off' : to}`).join(' ')

const grebe = await loadGrebeNode()
const opening31 = 'XGID=-b----E-C---eE---c-e----B-:0:0:1:31:0:0:0:0:10'

for (const tier of ['quick', 'smart']) {
  const { ply, candidates } = grebe.analyze(opening31, { tier })
  const best = candidates.slice(0, 3).map(c => `${spell(c.move)} (${c.cubefulEquity.toFixed(3)})`)
  console.log(`${tier}, ${ply}-ply: ${best.join(', ')}`)
}

const cube = grebe.analyze('XGID=-b----E-C---eE---c-e----B-:0:0:1:00:0:0:0:0:10')
console.log(`the opening's cube decision: ${cube.verdict}`)

grebe.close()
