/*
play/dice.js — The dice that BackgammonDB's /play rolls in a game against
Grebe. This file is the one the site builds from; the public Grebe
repository carries a copy of it at play/dice.js, made at each snapshot.

Where the dice come from. Every draw comes from the browser's own random
number generator, crypto.getRandomValues: the source that browsers use to
make encryption keys. No server takes part in a roll, and nothing about the
game (the position, the cube, Grebe's strength) reaches the draw.

When the dice are drawn. Grebe makes its cube decision first, and only then
are the dice drawn for the roll. Each draw is saved in the running game's
record before the board shows it, so a reload replays the same draws in
the same order: a reload cannot change a roll.

From a draw to a face. A draw is a whole number from 0 to 4,294,967,295
(2^32 − 1). It is stored divided by 2^32: a fraction from 0 up to, but never
reaching, 1. dieFace turns a draw into a face, and two faces make a roll;
the opening takes one die for each side and draws again on a tie.

Every face is equally likely. 2^32 is not a multiple of 6, so dieFace uses
only the first 4,294,967,292 draws (6 × 715,827,882), and each face owns
exactly 715,827,882 of them: draws 0 to 715,827,881 make a 1, the next
715,827,882 make a 2, and so on. The last four draws (4,294,967,292 to
4,294,967,295) are thrown away and drawn again. That happens about once in
a billion draws. The thrown-away draw is still saved, so a reload replays
it too.

History. Until 2026-11-27 the rule was 1 + floor(draw × 6), over all 2^32
draws. Faces 1, 2, 4 and 5 then had one draw more than faces 3 and 6, a
difference of 1.4 parts in a billion. The two rules give the same face for
every draw but 16: twelve where the faces' edges moved, and the four now
drawn again. A game saved under the old rule replays the same dice unless
one of its draws is one of those 16, about one game in two million.

This module imports nothing.

Exports: cryptoRandom(), recordedRng(), dieFace(), ACCEPTED_DRAWS, DRAWS_PER_FACE
*/

/** @returns {number} a draw from the browser's random source, as a fraction from 0 up to, but never reaching, 1 */
export function cryptoRandom () {
  return crypto.getRandomValues(new Uint32Array(1))[0] / 2 ** 32
}

/**
 * The dice generator: the record's draws in order, then new draws, each
 * appended to the record before it is used.
 *
 * @param {object} record the running game, with its `draws` array
 * @param {Function} [random] (index) → a draw as a fraction of 2^32; the browser's source by default
 * @returns {Function} the referee's rng: () → a draw as a fraction of 2^32
 */
export function recordedRng (record, random = cryptoRandom) {
  let next = 0
  return () => {
    if (next < record.draws.length) return record.draws[next++]
    const value = random(next)
    record.draws.push(value)
    next++
    return value
  }
}

// The draws that dieFace uses: the largest multiple of 6 below 2^32.
export const ACCEPTED_DRAWS = 4294967292

// How many draws make each face: ACCEPTED_DRAWS / 6.
export const DRAWS_PER_FACE = 715827882

/**
 * One die: draws until one falls below ACCEPTED_DRAWS, then maps it to its
 * face (the module header).
 *
 * @param {Function} rng () → a fraction from 0 up to, but never reaching, 1
 * @returns {number} a face from 1 to 6
 */
export function dieFace (rng) {
  for (;;) {
    const draw = Math.floor(rng() * 2 ** 32)
    if (draw < ACCEPTED_DRAWS) return 1 + Math.floor(draw / DRAWS_PER_FACE)
  }
}
