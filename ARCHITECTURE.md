# Deterministic Musical Prediction Engine
## Architecture Proposal — v0.1

**Status:** Architecture proposal; implementation intentionally deferred pending approval.  
**Language target:** C++17, STL only.  
**Scope:** Standalone deterministic musical prediction core, designed for later integration with the IDSR semantic graph.

---

## 1. Fundamental constraints

The engine is a deterministic, rule-based scorer. It does not use neural networks, Python, PyTorch, ONNX, opaque machine-learning models, or external heavy dependencies.

The intended runtime has three explainable scoring layers:

1. Micro / inertia — local melodic motion and rhythmic continuity.
2. Phrase / gravity — competing tonal hypotheses, stability, and metric resolution.
3. Context / memory — previously observed interval and rhythmic motifs, repetitions, and transposition.

All layer weights and tunable coefficients must be provided through parameter structures. No behavior-defining magic constants should be hidden in implementation files.

The engine produces ranked hypotheses, not certainty about an unknowable continuation. A short prefix of two or three notes is generally insufficient to identify a unique continuation. Therefore, tonal and structural inference must preserve competing hypotheses and expose uncertainty.

## 2. Proposed repository layout

```text
prediction/
├── ARCHITECTURE.md
├── README.md
├── CMakeLists.txt
├── include/
│   └── prediction/
│       ├── pitch.hpp
│       ├── rhythm.hpp
│       ├── event.hpp
│       ├── context.hpp
│       ├── parameters.hpp
│       ├── prediction.hpp
│       ├── engine.hpp
│       └── infill.hpp
├── src/
│   ├── pitch.cpp
│   ├── rhythm.cpp
│   ├── micro_layer.cpp
│   ├── gravity_layer.cpp
│   ├── memory_layer.cpp
│   ├── scoring.cpp
│   ├── engine.cpp
│   └── infill.cpp
├── tests/
│   ├── fixtures/
│   ├── test_pitch.cpp
│   ├── test_rhythm.cpp
│   ├── test_forward.cpp
│   └── test_infill.cpp
└── benchmarks/
    └── benchmark.cpp
```

This is the target layout, not an assertion that these source files already exist.

## 3. Data model

### 3.1 Pitch and enharmonic spelling — `pitch.hpp`

```cpp
#pragma once

#include <cstdint>

namespace prediction {

enum class Letter : std::uint8_t {
	A, B, C, D, E, F, G
};

enum class Accidental : std::int8_t {
	DoubleFlat = -2,
	Flat = -1,
	Natural = 0,
	Sharp = 1,
	DoubleSharp = 2
};

struct SpelledPitch {
	Letter letter;
	Accidental accidental;
	std::int8_t octave;
};

struct Pitch {
	SpelledPitch spelling;
	std::int16_t midi;
	std::int8_t pitch_class;
};

} // namespace prediction
```

The sounding pitch and written spelling are separate but must be validated for consistency. MIDI alone is insufficient because enharmonic spellings such as C-sharp and D-flat may have different functional meanings.

### 3.2 Exact rhythm and metric position — `rhythm.hpp`

```cpp
#pragma once

#include <cstdint>

namespace prediction {

struct Rational {
	std::int32_t num;
	std::int32_t den;
};

struct MetricPosition {
	Rational offset;
	std::uint16_t measure_index;
};

struct Duration {
	Rational value;
};

} // namespace prediction
```

Rationals must be canonicalized: positive denominator, reduced by GCD, and checked for overflow. Musical offsets and durations must not be stored as floating-point approximations.

### 3.3 Event — `event.hpp`

```cpp
#pragma once

#include "pitch.hpp"
#include "rhythm.hpp"

namespace prediction {

struct NoteEvent {
	Pitch pitch;
	Duration duration;
	MetricPosition position;

	std::uint8_t velocity;
	bool tied_from_previous = false;
	bool tied_to_next = false;
};

} // namespace prediction
```

The initial proposal is monophonic. Voice identity and polyphonic stream separation should be handled by the upstream IDSR layer or by a future explicit voice identifier, not guessed silently by this core.

### 3.4 Online context — `context.hpp`

```cpp
#pragma once

#include <vector>
#include <deque>
#include "event.hpp"

namespace prediction {

struct MusicalContext {
	std::vector<NoteEvent> history;

	std::deque<std::vector<std::int16_t>> interval_motifs;
	std::deque<std::vector<Rational>> rhythm_motifs;

	std::int64_t elapsed_ticks = 0;
	std::uint32_t events_seen = 0;
};

} // namespace prediction
```

The final implementation should use bounded motif storage and explicit retention limits. Tonal hypotheses should be represented separately, with multiple candidates and uncertainty, rather than one prematurely fixed key.

### 3.5 External parameters — `parameters.hpp`

```cpp
#pragma once

namespace prediction {

struct LayerWeights {
	double micro = 1.0;
	double gravity = 1.0;
	double memory = 1.0;
};

struct MicroParameters {
	double inertia_weight = 0.30;
	double step_weight = 0.25;
	double leap_recovery_weight = 0.30;
	double rhythmic_weight = 0.15;
};

struct GravityParameters {
	double tonal_center_weight = 0.40;
	double stability_weight = 0.30;
	double resolution_weight = 0.30;
};

struct MemoryParameters {
	double exact_motif_weight = 0.40;
	double transposition_weight = 0.35;
	double rhythmic_pattern_weight = 0.25;
};

struct EngineParameters {
	LayerWeights weights;
	MicroParameters micro;
	GravityParameters gravity;
	MemoryParameters memory;

	unsigned top_k = 5;
	unsigned max_motif_length = 8;
};

} // namespace prediction
```

These are provisional starting values only. Validate every weight sum and parameter range at engine construction. Expose all coefficients, including temperature, decay, candidate ranges, memory limits, beam width, and search limits, in explicit parameter structures before implementation.

### 3.6 Scoring output — `prediction.hpp`

```cpp
#pragma once

#include <vector>
#include "event.hpp"

namespace prediction {

struct LayerBreakdown {
	double micro = 0.0;
	double gravity = 0.0;
	double memory = 0.0;
};

struct CandidatePrediction {
	NoteEvent event;

	double raw_score = 0.0;
	double confidence = 0.0;

	LayerBreakdown contributions;

	bool is_valid = true;
};

struct PredictionResult {
	std::vector<CandidatePrediction> candidates;
	double tension = 0.0;
	double tonal_uncertainty = 1.0;
};

} // namespace prediction
```

For Gap mode, the result must additionally carry the complete candidate event sequence, its exact total duration, boundary compatibility, and validity diagnostics. A single-note candidate structure is not sufficient for sequence infill.

## 4. Public API contract

### 4.1 Forward mode

Proposed `engine.hpp`:

```cpp
#pragma once

#include "context.hpp"
#include "parameters.hpp"
#include "prediction.hpp"

namespace prediction {

class PredictionEngine {
public:
	explicit PredictionEngine(const EngineParameters& parameters);

	void reset();

	void observe(const NoteEvent& event);

	PredictionResult predict_next() const;

	PredictionResult predict_gap(
		const std::vector<NoteEvent>& left_context,
		const std::vector<NoteEvent>& right_context,
		Duration exact_budget,
		MetricPosition start_position
	) const;

	const MusicalContext& context() const;

private:
	EngineParameters parameters_;
	MusicalContext context_;
};

} // namespace prediction
```

Contract:
- `observe(event)` validates and appends one event, then updates online state.
- `predict_next()` is read-only and does not mutate history.
- The output is deterministically ordered, with stable tie-breaking rules.
- Each candidate exposes raw layer scores, weighted layer contributions, final score, and normalized confidence.
- The candidate pitch and duration search ranges are configurable and documented.

### 4.2 Gap / Infill mode

Gap mode receives immutable left and right contexts, an exact duration budget, and a metric start position. It returns ranked, complete candidate sequences. It must never modify the original score or source representation.

Hard constraints:
- Exact rational duration sum equals the requested budget.
- No event crosses a prohibited measure or boundary.
- Rhythmic grammar and tie constraints are respected.
- Left and right boundary continuity is scored explicitly.
- Search limits (beam width, maximum events, candidate pitches, and branching factor) are configurable.
- If no valid sequence is found, return an explicit empty/unsatisfied result; never silently relax exact-budget constraints.

Use a bounded deterministic beam search or dynamic-programming formulation. Avoid enumerating an unbounded Cartesian product of pitches and durations.

## 5. Mathematical scoring

All three layer scores are normalized to [0,1]. Let candidate event be `x = (p, r, m)`, comprising pitch, duration, and metric position.

Combined raw score:

[
S(x)=w_1M(x)+w_2G(x)+w_3C(x)
]

where `w_i` are configured layer weights. Validate nonnegative weights and a positive total.

### 5.1 Layer 1 — Micro / inertia

Let:
- `p_t` be the latest sounding pitch in semitone units,
- `p_(t-1)` be the preceding pitch,
- `d_t = p_t - p_(t-1)`,
- `d_(t-1)` be the previous interval,
- `p` be the candidate pitch,
- `r_t` be the previous duration and `r` the candidate duration.

Directional inertia:

[
I(p)=
egin{cases}
1 & operatorname{sign}(p-p_t)=operatorname{sign}(d_t), d_t
e0\
0.5 & p=p_t\
0 & 	ext{otherwise}
end{cases}
]

Stepwise-motion preference:

[
T(p)=e^{-alpha |p-p_t|}
]

Leap compensation after a configurable leap threshold `J`:

[
L(p)=
mathbf{1}_{|d_t|ge J}
e^{-eta(|d_t|-J)}
e^{-gamma |(p-p_t)+operatorname{sign}(d_t)|}
]

This is an explicitly tunable heuristic, not a universal law of melody.

Rhythmic continuity:

[
R(r)=e^{-delta|log_2(r/r_t)|}
]

Use exact rational comparisons to determine ratios; floating point may be used for scoring after exact validity checks. Handle rests and zero-duration input as invalid or explicitly defined cases.

Micro layer:

[
M(x)=a_I I(p)+a_T T(p)+a_L L(p)+a_R R(r)
]

with nonnegative coefficients summing to one.

### 5.2 Layer 2 — Phrase and tonal gravity

Do not infer a single key prematurely. Maintain a set of competing key/mode hypotheses `k`.

Evidence score:

[
K(k)=sum_{i=1}^{N}q_i h_k(p_i)
]

where `q_i` is a configurable event weight (metric accent, duration, recency, and other permitted evidence) and `h_k` is a configured key/mode compatibility function. An optional key-signature hint modifies the prior; it does not prohibit chromatic notes or override observed evidence.

Normalize hypotheses:

[
P(k)=rac{e^{K(k)/	au}}{sum_j e^{K(j)/	au}}
]

where `tau > 0` is configurable. Track uncertainty, for example normalized entropy:

[
U=-rac{sum_k P(k)log P(k)}{log |mathcal K|}
]

with explicit handling of a one-hypothesis set.

Tonal stability:

[
G_s(p)=sum_k P(k)h^{stable}_k(p)
]

The stability function is mode-aware and configurable. Tonic, dominant, mediant, and other scale degrees must not be assigned universal fixed values; their roles depend on mode, harmony, phrase position, and context.

Metric landing:

[
G_r(x)=A(m),D(r),G_s(p)
]

where `A(m)` is a normalized metric-accent strength and `D(r)` is a bounded, normalized duration factor. Do not multiply raw duration values without normalization.

Resolution:

[
G_{res}(x)=operatorname{resolve}(x,	ext{recent tension state})
]

This term evaluates whether a candidate resolves a previously detected tension (e.g. leading-tone tendency or a configured suspension pattern), rather than merely rewarding stable notes.

Gravity layer:

[
G(x)=g_1G_s(p)+g_2G_r(x)+g_3G_{res}(x)
]

with nonnegative coefficients summing to one.

### 5.3 Layer 3 — Context and memory

Represent motifs as interval sequences and rhythmic-ratio sequences. Search bounded recent history for exact and transposed matches.

For a matched motif:

[
E(m)=rac{	ext{matching interval positions}}{	ext{motif length}}
]

Transposition matching compares interval sequences (which are invariant under transposition) and separately verifies the inferred pitch offset:

[
p'_i=p_i+Delta
]

Rhythmic-pattern similarity:

[
Q(r)=max_{minmathcal M_r}left(1-rac{D(r,m)}{D_{max}}ight)
]

where `D` is a configured normalized distance over exact rational duration ratios. Clamp the result to [0,1] and define the empty-memory case as neutral rather than a false match.

Memory layer:

[
C(x)=c_1E(x)+c_2T_{motif}(x)+c_3Q(x)
]

with nonnegative coefficients summing to one. Penalize accidental short matches through minimum motif length, match specificity, and bounded recency weighting. Store motif evidence so the output can explain which prior span caused the score.

### 5.4 Combined ranking and confidence

Weighted score:

[
S_i=w_1M_i+w_2G_i+w_3C_i
]

Normalized candidate-set score:

[
P_i=rac{e^{S_i/	au_s}}{sum_{j=1}^{N}e^{S_j/	au_s}}
]

This is a softmax-normalized ranking over the generated candidate set. It is **not automatically a calibrated real-world probability**. The output field `confidence` must be documented as candidate-set confidence until calibration is evaluated against held-out musical corpora.

For exact explainability, expose both:
- raw normalized layer values `M_i, G_i, C_i`;
- weighted contributions `w_1M_i, w_2G_i, w_3C_i`.

Also expose candidate-generation constraints and stable tie-break information where useful.

## 6. Gap objective

Let `X=(x_1,ldots,x_m)` be a candidate sequence with exact durations and budget `B`.

Hard duration condition:

[
sum_{i=1}^{m}operatorname{duration}(x_i)=B
]

Sequence objective:

[
S_{gap}(X)=sum_{i=1}^{m}S(x_i)
+lambda_LJ_L(X,L)
+lambda_RJ_R(X,R)
]

where `J_L` and `J_R` score melodic, rhythmic, tonal, and metric compatibility at the two boundaries. The exact budget and structural constraints are hard filters, not soft score terms.

The search must be deterministic and bounded. Candidate order and tie-breaking must be stable across runs and platforms for the same inputs and parameters.

## 7. Tension output

The engine should expose a separate bounded tension/attraction measure derived from:
- unresolved tonal tendencies;
- melodic interval displacement;
- phrase position and metric expectation;
- harmonic evidence, when supplied by IDSR.

Do not equate pitch-class dissonance alone with musical tension. The same note may be stable or unstable depending on harmonic and phrase context.

## 8. Mathematical and musical edge cases

| Case | Risk | Required treatment |
|---|---|---|
| Abrupt modulation | Old key dominates new evidence | Competing key hypotheses, configurable recency/decay, change-point evidence |
| Chromatic melody | Out-of-scale notes are suppressed | Explicit chromatic evidence and mode-aware hypotheses |
| Modal music | Major/minor assumptions misclassify gravity | Support modal profiles independently of key signature |
| Syncopation | Strong-beat landing heuristic becomes rigid | Separate pulse, beat strength, and note onset; configurable metric accent map |
| Anacrusis | First event receives incorrect metric phase | Explicit pickup/phase-unknown state |
| Enharmonic spelling | C-sharp and D-flat collapse | Preserve written spelling alongside sounding pitch |
| Polyphony | Voices are mixed into a false melody | Require upstream voice separation or explicit voice IDs |
| Tempo changes | Duration ratios drift | Represent notated duration independently from performed time/tempo |
| Ties and rests | Event count is confused with onset count | Model ties/rests explicitly in event stream |
| Sparse prefix | False certainty after two or three notes | Maintain uncertainty and multiple hypotheses |
| Motif coincidence | Short accidental pattern is over-recognized | Minimum motif length, specificity, recency, and match diagnostics |
| Rational overflow | Exact arithmetic silently wraps | Checked arithmetic and explicit errors |
| Search explosion | Gap mode exceeds runtime budget | Bounded candidate sets, beam width, event count, and complexity diagnostics |

## 9. Testing and performance contract

CLI harness should measure:
- Forward Top-1 and Top-3 accuracy, predicting from the second observed note onward.
- Gap exact-sequence match and event-level Top-K recall, with exact budget validation.
- Separate fixture groups: diatonic, chromatic, modal, syncopated, modulation, sequences, repeated motifs, and rests/ties as supported.
- Latency p50, p95, and p99, not only mean.
- Deterministic output repeatability.
- Exact rational arithmetic and enharmonic validation.
- Confidence calibration separately from ranking accuracy.

The target of less than 1 ms per Forward step is a benchmark objective, not a hardware-independent guarantee. Report hardware, compiler, optimization flags, context length, candidate count, and latency percentiles.

Avoid dynamic allocations in the critical Forward path after initialization where practical. Gap search may use bounded working storage, with explicit capacity limits.

## 10. Design decisions requiring approval before implementation

1. **Monophonic v1:** confirm that IDSR supplies a separated melody/voice stream. If not, add an explicit voice identifier before implementing the event pipeline.
2. **Pitch search range:** define default MIDI bounds and whether octave-equivalent candidates are allowed.
3. **Rhythm vocabulary:** define allowed duration values and tuplets for candidate generation.
4. **Meter model:** decide whether meter/time-signature and beat-accent maps are mandatory inputs or may be unknown.
5. **Tonal model:** select supported modes and whether harmonic chord evidence is supplied by IDSR.
6. **Memory horizon:** define bounded event history and motif retention policy.
7. **Gap search bounds:** define beam width, maximum missing events, and candidate count.
8. **Confidence wording:** retain candidate-set normalized confidence until separate calibration is demonstrated.

**No full implementation is included in this proposal.**
