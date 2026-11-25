// Grebe in a module Worker. Messages in: { id, xgid, tier }. Messages out:
// { id, answer } or { id, error }.
//
// The two-sided bearoff table holds one match score from the mover's side,
// and the engine rebuilds it (about a second) when the other side is on
// roll. So this Worker keeps one engine per side for the decisions in the
// table's class (tableSlot), and sends every other decision to the first.
// Each engine is loaded at its first use.
import { loadGrebe, tableSlot } from '../../js/grebe.mjs'

const baseUrl = new URL('../../', import.meta.url)
const engines = []

function engineFor (xgid) {
  const slot = tableSlot(xgid) ?? 0
  engines[slot] ??= loadGrebe({ baseUrl })
  return engines[slot]
}

self.onmessage = async ({ data }) => {
  try {
    const grebe = await engineFor(data.xgid)
    self.postMessage({ id: data.id, answer: grebe.analyze(data.xgid, { tier: data.tier }) })
  } catch (err) {
    self.postMessage({ id: data.id, error: String(err) })
  }
}
