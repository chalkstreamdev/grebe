/*
parsers/moveDisplay.js — Move-display helpers shared between the parser and
the UI. A canonical "moves" array is a list of `{from, to, hit}` sub-moves
in active-player POV (with the canonical bar/off slot numbering used by the
rest of the parser). This module turns that into:

  - collapseTransitoryMoves(moves): a shorter equivalent moves array with
    intermediate transit points removed (when the checker just passed
    through on its way somewhere else without hitting). This follows
    gnubg's notation rule exactly, which is load-bearing: the opening book
    is keyed on gnubg's move shape, so engine requests must send collapsed
    moves or they miss the book. Changing this rule changes book hit rates.
  - formatMoveLabel(moves, mover): the XG-style label string (e.g.
    "13/8 6/5", "bar/21*", "24/16(2)*"). Same logic the parser uses, lifted
    here so the UI can re-render labels live when the user toggles
    transitory-move collapsing.

Transitory-move collapsing
--------------------------
When XG plays one checker across multiple dice, the move list records the
intermediate landing points (e.g. a 5-2 played on the 20-point becomes
20→18, 18→13). Those landing points only matter to the player when
something happened there — namely a hit. If the checker just passed
through, the player thinks of the move as one continuous motion (20→13).
Collapsing keeps the start of every continuation chain, the end, and any
intermediate landing with `hit=true`. Non-chained sub-moves (separate
checkers) pass through untouched.

  20→18, 18→13            no hits     → 20→13
  25→23, 23→21*           hit on 21   → 25→21*
  24→22*, 22→19           hit on 22   → 24→22*, 22→19   (unchanged)
  13→11, 11→10*           hit on 10   → 13→10*
  bar/24/23/22/21         no hits     → bar/21
  bar/19/13/7/1           no hits     → bar/1

Bear-off (to=0 for bottom, to=25 for top) and bar-entry (from=0/25)
break a chain — collapse can't span across them.

Exports: collapseTransitoryMoves, formatMoveLabel
*/

import { PLAYER, ACTION_TYPE } from './constants.js'

/*
  Row label for a cube action (DOUBLE or TAKE_OR_PASS). A cube exchange is
  emitted as a chain of alternating decisions (see toCanonical), so the
  response label depends on responseDecision, and the escalating choices
  (beaver/raccoon) carry a "→ N" suffix showing the cube value they push to.
  Returns null for non-cube actions so callers keep their own CHECKER /
  GAME_END handling.
*/
/** @returns {string | null} */
export function cubeActionLabel (action) {
  if (action.type === ACTION_TYPE.DOUBLE) {
    if (action.cubeDecision === 'no-double') {
      return action.analysis?.tooGood ? 'Too good to double' : 'No double'
    }
    return `Double → ${(action.cubeBefore?.value ?? 1) * 2}`
  }
  if (action.type === ACTION_TYPE.TAKE_OR_PASS) {
    const next = (action.cubeBefore?.value ?? 1) * 2
    switch (action.responseDecision) {
      case 'pass': return 'Pass'
      case 'beaver': return `Beaver → ${next}`
      case 'raccoon': return `Raccoon → ${next}`
      default: return 'Take'
    }
  }
  return null
}

/*
  Uniform result line for a GAME_END action — the same string on the last row
  of every game, however it ended: the result type, the points won, and the
  running match score. A "(resigned)" / "(dropped)" marker disambiguates the
  ending; normal bear-off and settlement carry no marker. The scoreline is
  omitted when scoreAfter is absent (e.g. an abandoned game with no winner).

    Single, 2 pts · 2–1
    Gammon, 4 pts · 4–2 (resigned)
    Single, 1 pt · 1–0 (dropped)
*/
/** @returns {string} */
export function formatGameEndLabel (action) {
  const type = action.level === 'backgammon' ? 'Backgammon'
    : action.level === 'gammon' ? 'Gammon'
      : 'Single'
  const pts = `${action.pointsWon} pt${action.pointsWon === 1 ? '' : 's'}`
  const marker = action.terminationKind === 'resign' ? ' (resigned)'
    : action.terminationKind === 'drop' ? ' (dropped)'
      : ''
  const score = action.scoreAfter
    ? ` · ${action.scoreAfter.bottom}–${action.scoreAfter.top}`
    : ''
  return `${type}, ${pts}${score}${marker}`
}

/*
  Walk the input and remove intermediate landings that the checker just
  transited through (no hit). Returns a NEW array; never mutates the input.

  Chains do NOT need to be adjacent in the input. Two checkers each playing
  the same transit produce four sub-moves like [24→21, 24→21, 21→18, 21→18]
  — the first 24→21 chains with the first 21→18, and the second 24→21 with
  the second 21→18, so the output is two 24→18 segments (which the formatter
  renders as 24/18(2)). Greedy: when extending a chain, take the earliest
  unconsumed move whose `from` matches the current `to`. Result segments are
  ordered by the input position of each chain's LAST sub-move — a stable,
  deterministic order for engine requests; display order is normalized
  separately by formatMoveLabel.

  Collapsing is independent of the order sub-moves appear in: the same play
  is recorded in different orders by the played-move list and by a
  candidate's move list, so a played `13/11/6` must collapse the same way it
  does when previewed as a candidate. The chain START is detected up front
  (a move whose `from` no other sub-move lands on) rather than assuming the
  earliest unconsumed move begins a chain, and continuations are matched
  anywhere in the array, not just at a later index.

  Significance is a property of the POINT, not of the individual checker.
  When several checkers transit the same point and only one of them hits,
  the landing still matters for all of them — so two checkers running
  13→11→9 where the first hits on 11 collapse to "13/11*(2)" continuing to
  9, not to "13/11* 13/9". This is the rule gnubg's own notation follows,
  which matters beyond looks: the opening book is keyed on gnubg's move
  shape, so a per-checker rule would miss the book on exactly these plays.
  Verified against 119k stored plays across five ground units (2026-07-24,
  gnubg 1.08.003) — a play with no hit never keeps a junction (0 of 95,101),
  and every junction gnubg keeps is a hit point (7,873 of 7,873).
*/
/** @returns {Array<{from: number, to: number, hit: boolean}>} */
export function collapseTransitoryMoves (moves) {
  if (!moves || moves.length < 2) return moves ? moves.slice() : []

  // Hit points, not hit sub-moves — see the note above.
  const hitPoints = new Set(moves.filter(m => m.hit).map(m => m.to))
  const isHit = (m) => hitPoints.has(m.to)
  const consumed = new Array(moves.length).fill(false)
  const chains = []

  // Build the collapsed segments for the chain that starts at move `i`,
  // marking every sub-move it consumes along the way.
  const buildChain = (i) => {
    consumed[i] = true
    const segs = []
    let segStart = moves[i].from
    let cur = moves[i]
    let lastIdx = i
    while (true) {
      const hit = isHit(cur)
      const to = cur.to
      const atTerminal = (to === 0 || to === 25)

      // Find the next continuation from `to` (only if we could continue —
      // bar/off terminals can't be transited through).
      let nextIdx = -1
      if (!atTerminal) {
        for (let k = 0; k < moves.length; k++) {
          if (!consumed[k] && moves[k].from === to) { nextIdx = k; break }
        }
      }
      if (hit) {
        // Something happened here, so the landing is significant. Emit the
        // segment up to this point and start a new one. The flag is the
        // POINT's, so every checker pinned there renders with the star and
        // the identical labels group as "(2)" — matching gnubg.
        segs.push({ from: segStart, to, hit: true })
        segStart = to
      }
      if (atTerminal || nextIdx === -1) {
        if (!hit) segs.push({ from: segStart, to, hit: false })
        break
      }
      consumed[nextIdx] = true
      lastIdx = nextIdx
      cur = moves[nextIdx]
    }
    chains.push({ lastIdx, segs })
  }

  // A move is a continuation (not a chain start) when another sub-move lands
  // a checker on its `from` point. Bar entry (from 0/25) can't be transited
  // into, so it always starts a chain.
  const isContinuation = (i) => {
    const from = moves[i].from
    if (from === 0 || from === 25) return false
    for (let j = 0; j < moves.length; j++) {
      if (j !== i && moves[j].to === from) return true
    }
    return false
  }

  // Process genuine chain starts first. Anything still unconsumed afterwards
  // is a continuation whose parent hop wasn't present (e.g. one checker did
  // 13→11→6 while another independently played 11→6), so collapse it alone.
  for (let i = 0; i < moves.length; i++) {
    if (!consumed[i] && !isContinuation(i)) buildChain(i)
  }
  for (let i = 0; i < moves.length; i++) {
    if (!consumed[i]) buildChain(i)
  }

  chains.sort((a, b) => a.lastIdx - b.lastIdx)
  const result = []
  for (const c of chains) for (const s of c.segs) result.push(s)
  return result
}

/*
  Render slot numbers in the ACTIVE PLAYER's POV. Bottom plays canonical
  1..24 directly; top plays them backwards. Slot 0 is top's bar / bottom's
  off; slot 25 is bottom's bar / top's off — disambiguated using the
  passed-in mover.

  Two extra display rules carried over from the parser:
    (1) Continuations: chain a→b, b→c as a/b/c (e.g. 13/9 9/5 → 13/9/5).
    (2) Multiplicity: identical from→to lines collapse with a (n) suffix
        (24/16 24/16 → 24/16(2)). Hit asterisks stay on the to-token.

  Sub-move ordering is NORMALIZED, not taken from the input. XG files store
  each candidate's sub-moves in the move generator's arbitrary enumeration
  order (the same play appears as (4→2)(1→0) in one candidate and (1→0)(6→4)
  in its sibling), but XG's own UI sorts for display: highest origin first
  (bar highest), and on same-origin ties the higher destination first — which
  puts a bear-off after a point move from the same origin ("4/2 4/off",
  "3/1 3/off"). Verified against XG's analysis panel on nachtmare 07-08-2026
  game 3. Chains sort by their head origin and stay intact. Normalizing here
  is display-only: everything that matches moves (playedIndex, engine cache,
  book) compares sorted pairs, not labels or input order.
*/
/** @returns {string} */
export function formatMoveLabel (moves, mover) {
  if (!moves || !moves.length) return '—'
  const top = mover === PLAYER.TOP
  const slotToken = (slot) => {
    if (slot === 0) return top ? 'bar' : 'off'
    if (slot === 25) return top ? 'off' : 'bar'
    return String(top ? 25 - slot : slot)
  }
  const toToken = (slot, hit) => {
    const base = slotToken(slot)
    return hit ? `${base}*` : base
  }

  const lines = []
  let line = null
  for (const m of moves) {
    if (line && line.lastTo === m.from && line.lastTo !== 0 && line.lastTo !== 25) {
      line.tos.push({ slot: m.to, hit: m.hit })
      line.lastTo = m.to
    } else {
      line = { from: m.from, tos: [{ slot: m.to, hit: m.hit }], lastTo: m.to }
      lines.push(line)
    }
  }

  // Mover-POV pip value of a slot: bar = 25 … off = 0 for either seat, so a
  // single descending sort puts bar entries first and bear-offs last.
  const povValue = (slot) => top ? 25 - slot : slot
  lines.sort((a, b) => {
    const byFrom = povValue(b.from) - povValue(a.from)
    if (byFrom !== 0) return byFrom
    return povValue(b.lastTo) - povValue(a.lastTo)
  })

  const tokens = lines.map(l => {
    const head = slotToken(l.from)
    const tail = l.tos.map(t => toToken(t.slot, t.hit)).join('/')
    return `${head}/${tail}`
  })
  const grouped = []
  for (const t of tokens) {
    const last = grouped[grouped.length - 1]
    if (last && last.label === t) last.count += 1
    else grouped.push({ label: t, count: 1 })
  }
  return grouped.map(g => g.count > 1 ? `${g.label}(${g.count})` : g.label).join(' ')
}
