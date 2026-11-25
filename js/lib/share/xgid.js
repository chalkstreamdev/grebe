/*
share/xgid.js — Encode / decode the standard eXtreme Gammon XGID string.

XGID is the de-facto interchange format for a single backgammon position. It
captures the board + dice + cube + match score but carries NO analysis.

Wire format
-----------
  XGID=<position>:<cubeExp>:<cubeOwner>:<turn>:<dice>:<scoreB>:<scoreO>:<flags>:<matchLen>:<maxCube>

position
  26 characters, one per slot. Within XGID, the convention is:
    pos 0          O's bar          (= our top's bar       = our index 0)
    pos 1..24      points 1..24     (= our index 1..24, directly)
    pos 25         X's bar          (= our bottom's bar    = our index 25)
  Player encoding:
    '-'        empty
    'a'..'o'   1..15 O checkers     (our 'top' player)
    'A'..'O'   1..15 X checkers     (our 'bottom' player)
  So uppercase = bottom, lowercase = top. Our internal slot layout aligns
  with XGID's pos numbering 1:1 — no flipping needed, only the
  player-letter convention.

cubeExp / cubeOwner
  cubeExp: 0..10 — log2 of the cube value (0 = 1, 1 = 2, …, 10 = 1024).
  cubeOwner:  1 = X owns (bottom), -1 = O owns (top), 0 = centered.

turn
  1 = X (bottom) on roll, -1 = O (top) on roll, 0 = no-one (game over).

dice
  Two ASCII digits. "00" means "no dice rolled" — a cube decision moment
  (the actual cube state is independent).

scoreB / scoreO
  scoreB = X's (bottom's) score, scoreO = O's (top's) score.

flags
  Single integer. For match games this is the Crawford bit (1 = Crawford
  game in progress). For money games it's the Jacoby bit (1 = Jacoby in
  effect). matchLen disambiguates.

matchLen
  0 = money game, otherwise the match-to value.

maxCube
  The session's cube cap as an exponent — XG's "Cube limit" option, cap =
  2^value ("Maximum value of the cube" per XG2 help § XGID). Metadata about
  the table, not the position: XG writes its default cap 1024 as 10, but
  server-imported sessions carry other caps (cubeLimit 8 → 256 appears in
  real .xg files). Engines don't evaluate it — gnubg reads it only to treat
  the literal 0 as cubeless — and the backend pins it to 10 in canonical
  cache/book keys. We emit 10, matching XG's default; never emit 0 — the
  engine API rejects it as invalid_xgid.

Lossy directions
----------------
XGID has no fields for: player names, beavers as a separate rule, rolloutsize
of analysis, or anything we'd consider "context". Decoding fills those with
sensible defaults; the caller is responsible for layering in extra context
when it has any.

The "XGID=" prefix is part of the canonical string everywhere the app
stores or compares one (notebook entries, the editor's currentXgid, the
engine cache key). URLs are the exception: /analyze?xgid= and
/share?xgid= carry the bare body — xgidBody() — because "?xgid=XGID=…"
spells the name twice. Older /share links carry the prefix, so both forms
decode: decodeXgid and isXgid accept either.

Exports: encodeXgid(), decodeXgid(), isXgid(), xgidBody()
*/

import { PLAYER, CUBE_OWNER } from '../parsers/constants.js'

const EMPTY = '-'
const MAX_CHECKERS_PER_SLOT = 15
const DEFAULT_MAX_CUBE = 10

function slotChar (player, count) {
  if (!player || count === 0) return EMPTY
  const safeCount = Math.min(count, MAX_CHECKERS_PER_SLOT)
  const offset = safeCount - 1

  // 'A' = 1 X checker (= bottom). 'a' = 1 O checker (= top).
  const base = player === PLAYER.BOTTOM ? 'A' : 'a'
  return String.fromCharCode(base.charCodeAt(0) + offset)
}

function parseSlotChar (char) {
  if (!char || char === EMPTY) return { player: null, count: 0 }
  const code = char.charCodeAt(0)
  if (code >= 0x41 && code <= 0x4F) {
    // 'A'..'O' = 1..15 of bottom
    return { player: PLAYER.BOTTOM, count: code - 0x40 }
  }
  if (code >= 0x61 && code <= 0x6F) {
    // 'a'..'o' = 1..15 of top
    return { player: PLAYER.TOP, count: code - 0x60 }
  }
  throw new Error(`XGID: invalid slot character "${char}"`)
}

function cubeOwnerToXg (owner) {
  if (owner === CUBE_OWNER.BOTTOM) return 1
  if (owner === CUBE_OWNER.TOP) return -1
  return 0
}

function cubeOwnerFromXg (n) {
  if (n === 1) return CUBE_OWNER.BOTTOM
  if (n === -1) return CUBE_OWNER.TOP
  return CUBE_OWNER.CENTER
}

function turnToXg (player) {
  if (player === PLAYER.BOTTOM) return 1
  if (player === PLAYER.TOP) return -1
  return 0
}

function turnFromXg (n) {
  if (n === 1) return PLAYER.BOTTOM
  if (n === -1) return PLAYER.TOP
  return null
}

function diceToXg (dice) {
  if (!Array.isArray(dice) || dice.length !== 2) return '00'
  const d0 = Math.max(0, Math.min(6, dice[0] | 0))
  const d1 = Math.max(0, Math.min(6, dice[1] | 0))
  return `${d0}${d1}`
}

function diceFromXg (s) {
  if (!s || s === '00') return null
  if (s.length !== 2) return null
  const d0 = Number.parseInt(s[0], 10)
  const d1 = Number.parseInt(s[1], 10)
  if (!Number.isInteger(d0) || !Number.isInteger(d1)) return null
  if (d0 < 1 || d0 > 6 || d1 < 1 || d1 > 6) return null
  return [d0, d1]
}

/*
  Build a 26-char position string from the canonical Position. The mapping
  between our index and XGID slot is the identity (1..24 are points; 0 is
  top's bar = O's bar; 25 is bottom's bar = X's bar).
*/
function encodePositionString (position) {
  let out = ''
  for (let i = 0; i < 26; i++) {
    const p = position.points[i]
    out += slotChar(p?.player ?? null, p?.count ?? 0)
  }
  return out
}

function decodePositionString (str) {
  if (str.length !== 26) {
    throw new Error(`XGID: position field must be 26 chars (got ${str.length})`)
  }
  const points = []
  for (let i = 0; i < 26; i++) {
    points.push(parseSlotChar(str[i]))
  }

  // Off counts are not stored in XGID — derive as (15 - on-board for that
  // player). On-board includes the bar (which counts as still-in-play).
  let topOn = 0
  let bottomOn = 0
  for (const p of points) {
    if (p.player === PLAYER.BOTTOM) bottomOn += p.count
    else if (p.player === PLAYER.TOP) topOn += p.count
  }
  return {
    points,
    off: {
      top: Math.max(0, 15 - topOn),
      bottom: Math.max(0, 15 - bottomOn),
    },
  }
}

/**
 * Encode the canonical position + context as an XGID string (with the
 * leading "XGID=" prefix).
 *
 * @returns {string}
 */
export function encodeXgid (position, context = {}) {
  if (!position) throw new Error('encodeXgid: position is required')
  const {
    cubeValue = 1,
    cubeOwner = CUBE_OWNER.CENTER,
    turn = position.turn ?? null,
    dice = null,
    scoreBottom = 0,
    scoreTop = 0,
    matchLength = 0,
    crawford = false,
    jacoby = false,
    maxCube = DEFAULT_MAX_CUBE,
  } = context

  const cubeExp = Math.max(0, Math.round(Math.log2(cubeValue || 1)))

  // For match play the flags field is the Crawford bit; for money games it's
  // the Jacoby bit. matchLength disambiguates at decode time.
  const flags = matchLength > 0 ? (crawford ? 1 : 0) : (jacoby ? 1 : 0)

  const positionStr = encodePositionString(position)
  const fields = [
    positionStr,
    cubeExp,
    cubeOwnerToXg(cubeOwner),
    turnToXg(turn),
    diceToXg(dice),
    scoreBottom,
    scoreTop,
    flags,
    matchLength,
    maxCube,
  ]
  return `XGID=${fields.join(':')}`
}

/**
 * Decode an XGID string into { position, context }. Throws on malformed
 * input — XGID is a precise format and ambiguity is a bug, not an empty
 * fallback.
 *
 * @returns {{ position: object, context: object }}
 */
export function decodeXgid (raw) {
  if (typeof raw !== 'string') throw new Error('decodeXgid: input must be a string')
  const parts = xgidBody(raw).split(':')
  if (parts.length < 10) {
    throw new Error(`XGID: expected 10 fields, got ${parts.length}`)
  }
  const [
    positionStr,
    cubeExpStr,
    cubeOwnerStr,
    turnStr,
    diceStr,
    scoreBStr,
    scoreOStr,
    flagsStr,
    matchLenStr,
    maxCubeStr,
  ] = parts

  const { points, off } = decodePositionString(positionStr)
  const turn = turnFromXg(Number.parseInt(turnStr, 10))
  const position = { points, off, turn }

  const matchLength = Number.parseInt(matchLenStr, 10) || 0
  const flags = Number.parseInt(flagsStr, 10) || 0

  const context = {
    cubeValue: 2 ** (Number.parseInt(cubeExpStr, 10) || 0),
    cubeOwner: cubeOwnerFromXg(Number.parseInt(cubeOwnerStr, 10)),
    turn,
    dice: diceFromXg(diceStr),
    scoreBottom: Number.parseInt(scoreBStr, 10) || 0,
    scoreTop: Number.parseInt(scoreOStr, 10) || 0,
    matchLength,

    // Match play: the flag is Crawford. Money play: it's Jacoby.
    crawford: matchLength > 0 ? (flags & 1) === 1 : false,
    jacoby: matchLength === 0 ? (flags & 1) === 1 : false,
    maxCube: Number.parseInt(maxCubeStr, 10) || DEFAULT_MAX_CUBE,
  }

  return { position, context }
}

// The string without its "XGID=" prefix (case-insensitive, trimmed); a bare
// body passes through unchanged.
/** @returns {string} */
export function xgidBody (xgid) {
  const trimmed = xgid.trim()
  return trimmed.toUpperCase().startsWith('XGID=') ? trimmed.slice('XGID='.length) : trimmed
}

/*
  True for a full "XGID=…" string and for a bare body without the prefix —
  XG's own URLs and forum posts routinely drop it. A bare body is
  unambiguous: exactly ten colon-separated fields whose first is the 26-char
  position string and whose rest are integers.
*/
/** @returns {boolean} */
export function isXgid (s) {
  if (typeof s !== 'string') return false
  const trimmed = s.trim()
  if (trimmed.toUpperCase().startsWith('XGID=')) return true
  const fields = trimmed.split(':')
  return fields.length === 10
    && /^[-A-Oa-o]{26}$/.test(fields[0])
    && fields.slice(1).every(f => /^-?\d+$/.test(f))
}
