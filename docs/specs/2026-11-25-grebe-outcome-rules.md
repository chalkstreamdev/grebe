# Grebe's outcome rules: the description that the code was written from

- **Date:** 2026-11-25
- **Status:** Final. `src/outcome_rules.c` and `src/outcome_rules.h` were written from this text.
- **Scope:** The step that turns the network's five outputs into Grebe's five probabilities. This file is the public copy of a BackgammonDB spec with the same name. `NOTICE.md` § The outcome rules says where the method comes from and how the code was written.
- **Related:**
  - [`../../NOTICE.md`](../../NOTICE.md) — § The outcome rules
  - [`../../src/outcome_rules.c`](../../src/outcome_rules.c) — the code

One session wrote the section below. A second session read it, and no other code, and wrote the two source files. The section is that second session's whole source, word for word.

## The description

This section is the writer's only source.

### What to write

Two files in plain C99, with no dependency beyond the C standard headers:

- `outcome_rules.h` — declares one function. C++ code includes this header too, so it needs an `extern "C"` guard and an include guard.
- `outcome_rules.c` — defines it.

```c
void bgdb_outcome_rules (const float* x, const float* raw, float probs[5]);
```

- `x` holds 196 floats: one position, encoded as § The position describes.
- `raw` holds the network's five outputs for that position. Each is between 0 and 1.
- `probs` receives the five results. `raw` and `probs` do not overlap.
- The function is pure. It reads `x` and `raw`, writes `probs`, and touches nothing else: no global, no allocation, no input or output.

Style: 2-space indentation, a space between a function's name and its parameter list, `const float* x` for pointers. Each file opens with a comment block that says what the file does. That block also says that the code was written from this description, `docs/specs/2026-11-25-grebe-outcome-rules.md`, by a writer who read no other code.

The build compiles the file with `-O3 -Wall -ffp-contract=off`, natively with GCC and to WebAssembly with Emscripten. The code must give the same bits in both.

### The five outcomes

`raw` and `probs` hold five values in this order, all from the view of the side on roll, called the mover:

| Index | Outcome |
|---|---|
| 0 | The mover wins the game |
| 1 | The mover wins a gammon or a backgammon |
| 2 | The mover wins a backgammon |
| 3 | The mover loses a gammon or a backgammon |
| 4 | The mover loses a backgammon |

### The position

`x` has two blocks of 98 floats. Block A is `x[0]` to `x[97]` and holds the mover's checkers. Block B is `x[98]` to `x[195]` and holds the opponent's checkers.

Each block has the same layout:

| Offset in the block | Content |
|---|---|
| 0 to 95 | 24 groups of 4 floats, one group for each point |
| 96 | The side's checkers on the bar, divided by 2 |
| 97 | The side's checkers borne off, divided by 15. The rules do not read it. |

**Which point a group is.** Both blocks number the points as the mover numbers them. Group `g`, from 0 to 23, is the mover's point `g + 1` in both blocks. So block B's group `g` holds the opponent's checkers that stand on the mover's point `g + 1`.

**How many checkers a group holds.** A group of four floats `u0, u1, u2, u3` encodes a count `n`:

- `u0` is 1 when `n` is at least 1, else 0.
- `u1` is 1 when `n` is at least 2, else 0.
- `u2` is 1 when `n` is at least 3, else 0.
- `u3` is `(n - 3) / 2` when `n` is at least 4, else 0.

So `n = u0 + u1 + u2 + 2 * u3`. Every value is exact in a float, and the sum is a whole number. Round to the nearest whole number to read it. The count on the bar is 2 times the bar float, read the same way.

### Each side's own point numbers

Each side counts its own points from 1 to 24. Its own points 1 to 6 are its home board, where it bears off. Its own points 19 to 24 are the other side's home board.

- A mover's checker in group `g` stands on the mover's own point `g + 1`.
- An opponent's checker in group `g` stands on the opponent's own point `24 - g`.

### Four numbers for each side

Compute these four whole numbers for the mover from block A, and for the opponent from block B.

1. **On board.** The side's checkers on the 24 points plus its checkers on the bar.
2. **Rear index.** Take the highest own point number that holds a checker of the side, and subtract 1. When no point holds a checker of the side, the rear index is 0. When the side has a checker on the bar, the rear index is 24, whatever the points hold.
3. **Crossings off.** Each checker counts its quarter: 1 on the side's own points 1 to 6, 2 on its points 7 to 12, 3 on its points 13 to 18, and 4 on its points 19 to 24. A checker on the bar counts 5. Crossings off is the sum over the side's checkers.
4. **Crossings home.** Each checker counts its quarter minus 1, so a checker on the bar counts 4. Crossings home is that sum over the side's checkers, plus 1.

### Race

The position is a race when the mover's rear index plus the opponent's rear index is less than 24.

### Step 1: zero the outcomes that the board rules out

Start from a copy of `raw`. Set a value to 0 when its condition holds. All of this arithmetic is in whole numbers.

| Index | Set to 0 when |
|---|---|
| 1 | The opponent's on board is less than 15. Or the position is a race, and the mover's crossings off is greater than 8 times the opponent's crossings home. |
| 2 | The opponent's on board is less than 15. Or the position is a race, and the opponent's rear index is less than 18. |
| 3 | The mover's on board is less than 15. Or the position is a race, and the opponent's crossings off is greater than 8 times the mover's crossings home, minus 4. |
| 4 | The mover's on board is less than 15. Or the position is a race, and the mover's rear index is less than 18. |

For index 3, the right side is `8 * (the mover's crossings home) - 4`.

Index 0 never changes.

### Step 2: keep the nested outcomes in order

Apply four limits to the values from step 1, in this order. Each limit lowers a value that is greater than its bound, and leaves any other value as it is. The arithmetic is in single-precision floats.

1. Index 1 is at most index 0.
2. Index 3 is at most `1 - index 0`. Compute `1 - index 0` as one single-precision subtraction.
3. Index 2 is at most index 1, as limit 1 left it.
4. Index 4 is at most index 3, as limit 2 left it.

Write the five values to `probs`.

### Worked examples

The writer can test against these. Each board gives the checkers by own point number.

| # | Board | `raw` | `probs` | Why |
|---|---|---|---|---|
| 1 | The starting position: each side has 2 checkers on its own point 24, 5 on its 13, 3 on its 8 and 5 on its 6. | 0.5, 0.2, 0.01, 0.2, 0.01 | 0.5, 0.2, 0.01, 0.2, 0.01 | Both rear indexes are 23, so it is not a race. Both sides have 15 on board. No limit binds. |
| 2 | The starting position | 0.25, 0.5, 0.75, 0.875, 0.9375 | 0.25, 0.25, 0.25, 0.75, 0.75 | No value is zeroed. All four limits bind, and `1 - 0.25` is 0.75. |
| 3 | The mover has 15 checkers on its own point 6. The opponent has 14 checkers on its own point 6, and one borne off. | 0.5, 0.25, 0.125, 0.25, 0.125 | 0.5, 0, 0, 0, 0 | The opponent has 14 on board, so indexes 1 and 2 are zeroed. It is a race (5 + 5). The opponent's crossings off is 14, greater than `8 * 1 - 4`, so index 3 is zeroed. The mover's rear index is 5, so index 4 is zeroed. |
| 4 | The mover has 15 checkers on its own point 6. The opponent has 15 checkers on its own point 13. | 0.875, 0.5, 0.125, 0.0625, 0.03125 | 0.875, 0.5, 0, 0, 0 | A race (5 + 12). The mover's crossings off is 15, not greater than `8 * 31`, so index 1 stays. The opponent's rear index is 12, so index 2 is zeroed. The opponent's crossings off is 45, greater than `8 * 1 - 4`, so index 3 is zeroed. The mover's rear index is 5, so index 4 is zeroed. |
| 5 | The mover has 13 checkers on its own point 6 and 2 on the bar. The opponent has 15 checkers on its own point 1. | 0.125, 0.0625, 0.03125, 0.5, 0.25 | 0.125, 0.0625, 0.03125, 0.5, 0.25 | The mover's rear index is 24, so it is not a race (24 + 0). Both sides have 15 on board. No limit binds. |

In example 4 the opponent's crossings home is `15 * 2 + 1 = 31`. In example 3 the mover's crossings home is `15 * 0 + 1 = 1`.

## How the result was checked

- **Against the function it replaces.** A test program gave PureTD's function and the new one the same inputs: random boards of six kinds (contact, race, bear-off, races near the bounds of the gammon rules, checkers on the bar, and illegal boards with both sides on one point), each with four kinds of `raw` vector. All 240 million comparisons were equal, bit for bit. Every clause of the rules and every bound was reached.
- **Against the engine's recorded answers.** The native tests passed against the golden files that the earlier build wrote. A parity run compared 3,500 decisions of the new WebAssembly build with the answers that the earlier build recorded: none differ.
- **In this repo.** `tests/test_native.cpp` runs the five worked examples above.
