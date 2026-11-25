/*
 * outcome_rules.h
 *
 * Declares bgdb_outcome_rules. The function turns the five outputs of the
 * network into the five probabilities of one backgammon position.
 *
 *   x      196 floats: the encoded position. The function does not change it.
 *   raw    5 floats: the outputs of the network, each between 0 and 1.
 *          The function does not change it.
 *   probs  5 floats: receives the results. It does not overlap raw.
 *
 * The five values are in this order, from the view of the side on roll:
 * win, win a gammon or a backgammon, win a backgammon, lose a gammon or a
 * backgammon, lose a backgammon.
 *
 * Provenance: this code was written from the description in
 * docs/specs/2026-11-25-grebe-outcome-rules.md. The writer read that
 * description and no other code.
 */

#ifndef BGDB_OUTCOME_RULES_H
#define BGDB_OUTCOME_RULES_H

#ifdef __cplusplus
extern "C" {
#endif

void bgdb_outcome_rules (const float* x, const float* raw, float probs[5]);

#ifdef __cplusplus
}
#endif

#endif
