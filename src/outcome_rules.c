/*
 * outcome_rules.c
 *
 * Defines bgdb_outcome_rules. The function turns the five outputs of the
 * network into the five probabilities of one backgammon position.
 *
 * Step 1 sets to 0 each gammon or backgammon outcome that the board rules
 * out. Step 2 keeps the nested outcomes in order: a gammon is not more
 * probable than the win or the loss that contains it, and a backgammon is
 * not more probable than a gammon.
 *
 * The counts and the conditions use whole numbers. The limits use
 * single-precision floats. The function is pure: it has no global state,
 * no allocation and no input or output.
 *
 * Provenance: this code was written from the description in
 * docs/specs/2026-11-25-grebe-outcome-rules.md. The writer read that
 * description and no other code.
 */

#include "outcome_rules.h"

enum {
  POINT_COUNT = 24,
  GROUP_SIZE = 4,
  BLOCK_SIZE = 98,
  BAR_OFFSET = 96,
  FULL_SIDE = 15
};

enum {
  WIN,
  WIN_GAMMON,
  WIN_BACKGAMMON,
  LOSE_GAMMON,
  LOSE_BACKGAMMON,
  OUTCOME_COUNT
};

/* The four whole numbers that the rules read for one side. */
typedef struct {
  int on_board;
  int rear_index;
  int crossings_off;
  int crossings_home;
} side_counts;

/* Reads a checker count. The encoding holds it as an exact float. */
static int read_count (float value)
{
  return (int) (value + 0.5f);
}

/*
 * Counts one side from its block of 98 floats. Both blocks use the point
 * numbers of the mover. A side's own point is g + 1 for the mover and
 * 24 - g for the opponent.
 */
static side_counts count_side (const float* block, int is_opponent)
{
  side_counts side = { 0, 0, 0, 1 };

  for (int g = 0; g < POINT_COUNT; g++) {
    const float* u = block + GROUP_SIZE * g;
    const int n = read_count (u[0] + u[1] + u[2] + 2.0f * u[3]);

    if (n > 0) {
      const int point = is_opponent ? POINT_COUNT - g : g + 1;
      const int quarter = (point - 1) / 6 + 1;

      side.on_board += n;
      side.crossings_off += n * quarter;
      side.crossings_home += n * (quarter - 1);

      if (point - 1 > side.rear_index) {
        side.rear_index = point - 1;
      }
    }
  }

  /* A checker on the bar is behind all 24 points. Its quarter is 5. */
  const int bar = read_count (2.0f * block[BAR_OFFSET]);

  if (bar > 0) {
    side.on_board += bar;
    side.crossings_off += 5 * bar;
    side.crossings_home += 4 * bar;
    side.rear_index = POINT_COUNT;
  }

  return side;
}

void bgdb_outcome_rules (const float* x, const float* raw, float probs[5])
{
  const side_counts mover = count_side (x, 0);
  const side_counts opponent = count_side (x + BLOCK_SIZE, 1);
  const int race = mover.rear_index + opponent.rear_index < POINT_COUNT;
  const int mover_short = mover.on_board < FULL_SIDE;
  const int opponent_short = opponent.on_board < FULL_SIDE;

  for (int i = 0; i < OUTCOME_COUNT; i++) {
    probs[i] = raw[i];
  }

  /* Step 1: zero the outcomes that the board rules out. */
  if (opponent_short || (race && mover.crossings_off > 8 * opponent.crossings_home)) {
    probs[WIN_GAMMON] = 0.0f;
  }

  if (opponent_short || (race && opponent.rear_index < 18)) {
    probs[WIN_BACKGAMMON] = 0.0f;
  }

  if (mover_short || (race && opponent.crossings_off > 8 * mover.crossings_home - 4)) {
    probs[LOSE_GAMMON] = 0.0f;
  }

  if (mover_short || (race && mover.rear_index < 18)) {
    probs[LOSE_BACKGAMMON] = 0.0f;
  }

  /* Step 2: keep the nested outcomes in order. */
  const float lose = 1.0f - probs[WIN];

  if (probs[WIN_GAMMON] > probs[WIN]) {
    probs[WIN_GAMMON] = probs[WIN];
  }

  if (probs[LOSE_GAMMON] > lose) {
    probs[LOSE_GAMMON] = lose;
  }

  if (probs[WIN_BACKGAMMON] > probs[WIN_GAMMON]) {
    probs[WIN_BACKGAMMON] = probs[WIN_GAMMON];
  }

  if (probs[LOSE_BACKGAMMON] > probs[LOSE_GAMMON]) {
    probs[LOSE_BACKGAMMON] = probs[LOSE_GAMMON];
  }
}
