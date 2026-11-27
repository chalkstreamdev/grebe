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

From a draw to a face. A draw is a whole number from 0 to 2^32 − 1, divided
by 2^32 to give a float in [0, 1). dieFace turns that float into a face:
1 + floor(draw × 6). Two draws make a roll; the opening takes one die for
each side and draws again on a tie.

The rounding. 2^32 is not a multiple of 6, so the six faces cannot have the
same number of draws. Faces 1, 2, 4 and 5 each have 715,827,883 of the
4,294,967,296 draws; faces 3 and 6 each have 715,827,882. The difference is
one draw in about 716 million: 1.4 parts in a billion.

This module imports nothing.

Exports: cryptoRandom(), recordedRng(), dieFace()
*/

/** @returns {number} a uniform float in [0, 1) from the browser's random source */
export function cryptoRandom () {
  return crypto.getRandomValues(new Uint32Array(1))[0] / 2 ** 32
}

/**
 * The dice generator: the record's draws in order, then new draws, each
 * appended to the record before it is used.
 *
 * @param {object} record the running game, with its `draws` array
 * @param {Function} [random] (index) → a float in [0, 1); the browser's source by default
 * @returns {Function} the referee's rng: () → a float in [0, 1)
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

/**
 * One die from one draw.
 *
 * @param {Function} rng () → a float in [0, 1)
 * @returns {number} a face from 1 to 6
 */
export function dieFace (rng) {
  return 1 + Math.floor(rng() * 6)
}
