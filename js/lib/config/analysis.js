// src/config/analysis.json as a module (Grebe release plan Decision 3).
export default {
  "$comment": "Equity-loss thresholds for classifying analyzed moves. min = lowest equity loss in the band (negative numbers; closer to 0 = better). A move's loss is matched against bands in order — the first band whose min it meets wins. A final howler band catching everything below blunder is appended in code (constants.js ERROR_THRESHOLDS), giving the same six-band shape the live user table (userSettings buildErrorThresholds) emits. Adjust here without touching code.",
  "errorThresholds": [
    {
      "class": "good",
      "min": -0.02
    },
    {
      "class": "doubtful",
      "min": -0.04
    },
    {
      "class": "bad",
      "min": -0.06
    },
    {
      "class": "very-bad",
      "min": -0.08
    },
    {
      "class": "blunder",
      "min": -0.2
    }
  ],
  "prBands": {
    "$comment": "Performance Rating bands per the XG manual (see docs/features/performance-rating.md). PR is lower-is-better; a player's PR falls into the first band whose `max` it is below. The 'Distracted' catch-all is appended in code (matchStats.js). `color` is a Tailwind text class applied wherever the PR number is rendered (see components/ui/BasePr.vue); `bg` is the matching background class used to paint the colored band segments behind the library PR range sliders (see components/ui/BasePrRangeSlider.vue); `hex` is the `bg` color as a hex value, feeding the continuous PR ramp (utils/prColor.js) that tints chart fills between band colors.",
    "bands": [
      {
        "max": 2.5,
        "level": "World Champ",
        "color": "text-emerald-300 underline",
        "bg": "bg-emerald-300/80",
        "hex": "#6ee7b7"
      },
      {
        "max": 5,
        "level": "World Class",
        "color": "text-emerald-300",
        "bg": "bg-emerald-400/70",
        "hex": "#34d399"
      },
      {
        "max": 7.5,
        "level": "Expert",
        "color": "text-emerald-400",
        "bg": "bg-emerald-500/70",
        "hex": "#10b981"
      },
      {
        "max": 12.5,
        "level": "Advanced",
        "color": "text-lime-300",
        "bg": "bg-lime-400/70",
        "hex": "#a3e635"
      },
      {
        "max": 17.5,
        "level": "Intermediate",
        "color": "text-yellow-300",
        "bg": "bg-yellow-400/70",
        "hex": "#facc15"
      },
      {
        "max": 22.5,
        "level": "Casual Player",
        "color": "text-amber-400",
        "bg": "bg-amber-500/70",
        "hex": "#f59e0b"
      },
      {
        "max": 30,
        "level": "Beginner",
        "color": "text-orange-400",
        "bg": "bg-orange-500/70",
        "hex": "#f97316"
      }
    ],
    "catchAll": {
      "level": "Distracted",
      "color": "text-rose-500",
      "bg": "bg-rose-500/70",
      "hex": "#f43f5e"
    }
  },
  "luck": {
    "$comment": "XG dice-luck presentation. defaultJokerThreshold: the normalized-equity swing on a single roll (positive magnitude) above which that roll is a joker (lucky) or, in the unlucky direction, an anti-joker; user-overridable via userSettings.jokerThreshold. bands: XG's per-roll luck descriptor table (symmetric); a per-roll value falls into the first band whose `max` it is below (ordered most-unlucky to most-lucky). The open top band uses a large sentinel max resolved to Infinity in code (see constants.js LUCK_BANDS). gradient: luck text color ramp — `base` (near-neutral, tuned for the dark UI) at ~0 luck lerping to `lucky`/`unlucky` by sign, saturating at `clamp` magnitude (the band extremes).",
    "defaultJokerThreshold": 0.3,
    "bands": [
      {
        "max": -0.04,
        "name": "Not your day"
      },
      {
        "max": -0.03,
        "name": "Very unlucky"
      },
      {
        "max": -0.02,
        "name": "Unlucky"
      },
      {
        "max": -0.01,
        "name": "Quite unlucky"
      },
      {
        "max": -0.002,
        "name": "Average"
      },
      {
        "max": 0.002,
        "name": "Insignificant"
      },
      {
        "max": 0.01,
        "name": "Average"
      },
      {
        "max": 0.02,
        "name": "Quite lucky"
      },
      {
        "max": 0.03,
        "name": "Lucky"
      },
      {
        "max": 0.04,
        "name": "Very lucky"
      },
      {
        "max": 1000000000,
        "name": "It's in the wrist"
      }
    ],
    "gradient": {
      "clamp": 0.04,
      "base": "#71717a",
      "lucky": "#34d399",
      "unlucky": "#f87171"
    }
  },
  "cubeObviousness": {
    "$comment": "Equity gaps (in cubeful equity) used to classify a cube decision as 'obvious' per the XG2 manual §Performance '5. Decisions', which defines the exclusions verbatim: 'A double action where the equity before doubling and after doubling is the same (optional double)'; '...the equity before doubling is 0.200 larger than the equity after the double (obvious non double)'; '...the equity before doubling is 0.200 larger than the equity after a drop (obvious too good to double)'; '...the equity before and after a double is very negative'. So noDoubleGap and tooGoodGap (0.200) are the manual's own constants. 'Optional' applies only when the opponent's correct answer is a pass, so the no-double equity equals the cash: XG breaks a no-double / double-take tie toward the double (it stores errCube 0.0001 for holding even at bit-identical equities, match-08-07-2026 g8 and match-15-05-2026 g3) and counts the double made there (match-12-11-2026 g5). optionalGap is NOT a tunable window — the manual requires the equities to be THE SAME; the 1e-5 here is only an engine-noise guard for equality on the file's f32 equities. It is pinned between fixture-verified cash gaps: XG treats a 1.8e-6 gap as equal (match-08-07-2026 g3, equB 0.9999982 vs equDrop 1.0 — a doubled cash XG excludes; the earlier 1e-6 guard missed it and over-counted) and counts a 0.0028 gap as a real decision (match-12-05-2026 g2, a doubled cash). veryNegative is the one empirically calibrated value (the manual gives no number): a full game's equity down, so merely trailing (-0.55, counted by XG) is kept while hopeless positions (-2.80, skipped by XG) are not. Obvious rows are visually muted in the action list.",
    "optionalGap": 0.00001,
    "noDoubleGap": 0.2,
    "tooGoodGap": 0.2,
    "veryNegative": -1
  }
}
