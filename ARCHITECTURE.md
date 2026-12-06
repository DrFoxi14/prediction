# Deterministic Musical Prediction Engine
## Architecture Proposal — v0.2

**Status:** Approved architectural direction; header and test implementation is the next phase.  
**Language target:** C++17, STL only.  
**Scope:** Standalone deterministic, monophonic prediction core designed for later integration with the IDSR semantic graph.  
**Model boundary:** One melodic voice is predicted in v1. An optional harmonic hint carries chord/bass evidence from other IDSR voices without making the predictor polyphonic.

---

## 1. Fundamental constraints and v1 scope

The engine is a deterministic, rule-based scorer. It does not use neural networks, Python, PyTorch, ONNX, opaque machine-learning models, or external heavy dependencies.

The intended runtime has three explainable scoring layers:

1. **Micro / inertia** — local melodic motion, leap compensation, and rhythmic continuity.
2. **Phrase / gravity** — competing tonal hypotheses, metric-aware stability, and resolution.
3. **Context / memory** — exact chromatic intervals, diatonic scale steps, melodic contour, repetitions, transposition, and rhythmic motifs.

All layer weights and tunable coefficients must be provided through parameter structures. No behavior-defining magic constants should be hidden in implementation files.

The engine produces ranked hypotheses, not certainty about an unknowable continuation. A short prefix of two or three notes is generally insufficient to identify a unique continuation. Tonal and structural inference must preserve competing hypotheses and expose uncertainty.

### 1.1 Monophonic v1 with optional harmonic context

The predicted event stream is monophonic. The context may optionally carry a current chord and/or bass note as a harmonic hint:

- the melodic predictor still generates one melodic event at a time;
- harmonic evidence adjusts tonal, stability, and candidate scores;
- absence of a harmonic hint must leave the engine fully functional;
- the hint is contextual evidence, not a hard restriction on allowed pitches.

This provides a stable integration point for IDSR's later multi-voice semantic graph without turning v1 into a polyphonic predictor.

## 2. Proposed repository layout

~~~text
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
│       ├── infill.hpp
│       ├── candidate_generator.hpp
│       └── engine.hpp
├── src/
│   ├── pitch.cpp
│   ├── rhythm.cpp
│   ├── candidate_generator.cpp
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
│   ├── test_candidates.cpp
│   ├── test_forward.cpp
│   └── test_infill.cpp
└── benchmarks/
    └── benchmark.cpp
~~~

This is the target layout, not an assertion that these source files already exist.

## 3. Data model

### 3.1 Pitch and enharmonic spelling — pitch.hpp

~~~cpp
#pragma once

#include <cstdint>

namespace prediction {

enum class Letter : std::uint8_t {
	C, D, E, F, G, A, B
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
~~~

The letter order is C-first and follows the natural-note sequence used by the spelling and octave conversion tables. Do not derive semitone values by assuming that the enum ordinal is a chromatic pitch-class value: natural-note semitone offsets must come from an explicit lookup table.

Use scientific pitch notation consistently: C4 is MIDI 60. The sounding pitch and written spelling are separate but must be validated for consistency. MIDI alone is insufficient because enharmonic spellings such as C-sharp and D-flat may have different functional meanings.

Candidate generation works initially in sounding MIDI pitch values. A deterministic spelling pass then assigns exactly one SpelledPitch to each sounding pitch candidate using the dominant tonal hypothesis and chromatic direction rules in section 7.

### 3.2 Exact rhythm, time signature, and metric position — rhythm.hpp

~~~cpp
#pragma once

#include <cstdint>
#include <vector>

namespace prediction {

struct Rational {
	std::int32_t num;
	std::int32_t den;
};

struct TimeSignature {
	std::uint8_t numerator;
	std::uint8_t denominator;

	// Each element is a group size measured in denominator-note units.
	// The elements must sum to numerator; empty means infer a conventional grouping.
	std::vector<std::uint8_t> pulse_grouping;
};

struct MetricPosition {
	// Exact offset from the beginning of the measure, expressed in whole-note units.
	Rational offset;
	std::uint16_t measure_index;
};

struct Duration {
	// Exact notated duration, expressed in whole-note units.
	Rational value;
};

} // namespace prediction
~~~

Examples of pulse grouping:

- 4/4 grouped as 2+2: numerator 4, denominator 4, grouping {2, 2}.
- 3/4 grouped as 3: numerator 3, denominator 4, grouping {3}.
- 6/8 grouped as 3+3: numerator 6, denominator 8, grouping {3, 3}.

A denominator-note unit has whole-note duration 1/denominator. The measure length is numerator/denominator whole notes. Group entries count these denominator-note units.

All rationals must be canonicalized: positive denominator, reduced by GCD, and checked for overflow. Musical offsets and durations must not be stored as floating-point approximations. The combination of TimeSignature and MetricPosition must be validated; offsets must lie within the relevant measure.

If pulse_grouping is empty, the meter helper may infer a conventional default grouping, but it must document and expose that inference. It must not pretend every meter has an unambiguous conventional grouping.

### 3.3 Event and rests — event.hpp

~~~cpp
#pragma once

#include <cstdint>
#include <optional>
#include "pitch.hpp"
#include "rhythm.hpp"

namespace prediction {

enum class EventType : std::uint8_t {
	Note,
	Rest
};

struct NoteEvent {
	EventType type = EventType::Note;
	std::optional<Pitch> pitch;

	Duration duration;
	MetricPosition position;

	std::uint8_t velocity = 0;
	bool tied_from_previous = false;
	bool tied_to_next = false;
};

} // namespace prediction
~~~

Event invariants:

- Note: type is Note and pitch is present.
- Rest: type is Rest and pitch is absent.
- Rests have no velocity and cannot participate in pitch-interval or tie calculations.
- Ties are valid only for notes and must be checked against adjacent note events.
- A rest is a real timed event, not a missing value. It contributes to phrase boundaries and rhythmic memory.

The initial prediction stream remains monophonic. Voice identity and polyphonic stream separation are handled by upstream IDSR.

### 3.4 Optional harmonic hint and online context — context.hpp

~~~cpp
#pragma once

#include <cstdint>
#include <deque>
#include <optional>
#include <vector>
#include "event.hpp"

namespace prediction {

struct HarmonicHint {
	std::vector<Pitch> chord_tones;
	std::optional<Pitch> bass;
	double strength = 1.0;
};

struct MusicalContext {
	std::vector<NoteEvent> history;

	TimeSignature time_signature;
	std::optional<HarmonicHint> harmonic_hint;

	std::deque<std::vector<std::int16_t>> chromatic_interval_motifs;
	std::deque<std::vector<std::int16_t>> diatonic_step_motifs;
	std::deque<std::vector<std::int8_t>> contour_motifs;
	std::deque<std::vector<Rational>> rhythm_motifs;

	std::int64_t elapsed_ticks = 0;
	std::uint32_t events_seen = 0;
};

} // namespace prediction
~~~

The harmonic hint is optional and may be updated as other IDSR voices change. Chord tones and bass are evidence only; they do not hard-filter candidate notes. The hint's strength must be validated and clamped or rejected according to a documented parameter policy.

For motifs:
- chromatic intervals store signed semitone differences;
- diatonic steps store signed scale-degree differences relative to a tonal hypothesis;
- contour stores -1 (down), 0 (same), +1 (up);
- rhythm motifs store exact duration ratios, not rounded floating-point values.

The final implementation must use bounded motif storage and explicit retention limits. Tonal hypotheses remain separate, with multiple candidates and uncertainty, rather than one prematurely fixed key.

### 3.5 External parameters — parameters.hpp

All coefficients below are starting defaults only. Their values must remain configurable.

~~~cpp
#pragma once

#include <vector>
#include "rhythm.hpp"

namespace prediction {

struct LayerWeights {
	double micro = 1.0;
	double gravity = 1.0;
	double memory = 1.0;
};

struct MicroParameters {
	double inertia_weight = 0.25;
	double step_weight = 0.25;
	double leap_recovery_weight = 0.30;
	double rhythmic_weight = 0.20;

	double step_decay = 0.25;
	std::int16_t leap_threshold_semitones = 5;
	double leap_growth_rate = 0.35;
	double return_step_decay = 1.0;
	double inertia_leap_attenuation = 0.70;
	double inertia_attenuation_rate = 0.25;
	double rhythmic_ratio_decay = 0.50;
};

struct GravityParameters {
	double tonal_center_weight = 0.35;
	double stability_weight = 0.30;
	double resolution_weight = 0.35;

	double tonal_memory_decay = 0.08;
	double tonal_temperature = 1.0;
	double harmonic_hint_weight = 0.50;

	double landing_base = 0.15;
	double landing_metric_weight = 0.55;
	double landing_duration_weight = 0.30;
	double neutral_stability = 0.50;
};

struct MemoryParameters {
	double exact_chromatic_weight = 0.20;
	double diatonic_step_weight = 0.25;
	double contour_weight = 0.15;
	double transposition_weight = 0.20;
	double rhythmic_pattern_weight = 0.20;

	unsigned min_motif_length = 3;
	unsigned max_motif_length = 8;
	unsigned max_stored_motifs = 128;
};

struct CandidateGeneratorParameters {
	std::int16_t midi_min = 36;
	std::int16_t midi_max = 96;
	std::uint8_t pitch_window_below = 12;
	std::uint8_t pitch_window_above = 12;

	std::vector<Rational> duration_vocabulary;
	bool include_rests = true;
	bool include_harmonic_tones = true;
	unsigned max_pitch_candidates = 128;
	unsigned max_event_candidates = 512;
};

struct InfillParameters {
	unsigned beam_width = 64;
	unsigned max_missing_events = 16;
	unsigned max_candidates_per_step = 128;
};

struct EngineParameters {
	LayerWeights weights;
	MicroParameters micro;
	GravityParameters gravity;
	MemoryParameters memory;
	CandidateGeneratorParameters candidates;
	InfillParameters infill;

	unsigned top_k = 5;
	bool debug_explanations = false;
};

} // namespace prediction
~~~

Validate every weight sum, coefficient range, duration vocabulary entry, MIDI bound, candidate cap, and search limit at engine construction. Expose all coefficients, including temperature, decay, pitch range, rhythm vocabulary, memory limits, beam width, and search limits. A debug flag may disable verbose explanation-string construction; numerical layer scores and weighted contributions must remain available in every prediction result.

### 3.6 Forward scoring output — prediction.hpp

~~~cpp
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

	// Each field is the weighted contribution to the final score.
	LayerBreakdown contributions;

	// Optional human-readable reasons, populated only in debug mode.
	std::vector<std::string> explanations;

	bool is_valid = true;
};

struct PredictionResult {
	std::vector<CandidatePrediction> candidates;
	double tension = 0.0;
	double tonal_uncertainty = 1.0;
};

} // namespace prediction
~~~

For every candidate, expose the three weighted contributions, the final raw score, and normalized candidate-set confidence. Raw unweighted layer values may also be exposed in a separate field if required for calibration; do not make the user reverse-engineer weights.

### 3.7 Gap return types — infill.hpp

~~~cpp
#pragma once

#include <vector>
#include "prediction.hpp"

namespace prediction {

struct GapCandidatePrediction {
	std::vector<NoteEvent> events;

	double raw_score = 0.0;
	double confidence = 0.0;
	LayerBreakdown contributions;

	Duration total_duration;
	double left_boundary_score = 0.0;
	double right_boundary_score = 0.0;

	bool is_valid = true;
};

struct GapPredictionResult {
	std::vector<GapCandidatePrediction> candidates;
	bool exact_budget_satisfied = false;
	bool search_truncated = false;
};

} // namespace prediction
~~~

A Gap candidate is a complete sequence of events, not a single-note prediction. Its layer contributions are aggregate sequence contributions; their aggregation and normalization rules must be identical across all candidates in the same Gap call. Gap confidence is normalized across complete candidate sequences, not across individual notes.

## 4. Public API contract

### 4.1 Forward and Gap modes

Proposed engine.hpp:

~~~cpp
#pragma once

#include "context.hpp"
#include "parameters.hpp"
#include "prediction.hpp"
#include "infill.hpp"

namespace prediction {

class PredictionEngine {
public:
	explicit PredictionEngine(const EngineParameters& parameters);

	void reset();

	void set_time_signature(const TimeSignature& time_signature);
	void set_harmonic_hint(const std::optional<HarmonicHint>& hint);

	void observe(const NoteEvent& event);

	PredictionResult predict_next() const;

	GapPredictionResult predict_gap(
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
~~~

Forward contract:

- set_time_signature validates meter and pulse grouping.
- set_harmonic_hint sets or clears optional chord/bass evidence.
- observe(event) validates and appends one note or rest, then updates online state.
- predict_next() is read-only and does not mutate history.
- The output is deterministically ordered, with stable tie-breaking rules.
- Each candidate exposes final score, three weighted layer contributions, and normalized confidence.
- If the history has too little information, the engine still returns candidates but exposes high uncertainty rather than fabricating a confident tonal interpretation.

Gap contract:

- predict_gap() returns GapPredictionResult, never PredictionResult.
- It receives immutable left and right contexts, an exact duration budget, and a metric start position.
- Every candidate contains its complete std::vector<NoteEvent> sequence.
- It never mutates the original score, the engine's forward history, or source representation.
- Exact duration, measure boundaries, tie validity, and supported rhythmic grammar are hard constraints.
- Boundary continuity is scored explicitly at both ends.
- If no valid candidate exists, return an empty result with exact_budget_satisfied=false; never silently relax hard constraints.

## 5. Mathematical scoring

All three layer scores are normalized to [0,1]. Let candidate event be x=(p,r,m), comprising pitch (when the event is a note), duration, and metric position.

Combined raw score:

\[
S(x)=w_1M(x)+w_2G(x)+w_3C(x)
\]

where w_i are configured layer weights. Validate nonnegative weights and a positive total.

### 5.1 Layer 1 — Micro / inertia

Let:
- p_t be the latest sounding pitch in semitone units;
- d_t = p_t - p_(t-1) be the preceding melodic interval;
- p be the candidate pitch;
- r_t be the previous relevant note duration and r the candidate duration.

Directional inertia:

\[
I(p)=
\begin{cases}
1 & \operatorname{sign}(p-p_t)=\operatorname{sign}(d_t),\ d_t\ne0\\
0.5 & p=p_t\\
0 & \text{otherwise}
\end{cases}
\]

Large leaps must weaken the inertia bonus so that inertia cannot overwhelm leap compensation. Define:

\[
A_I(d_t)=1-\rho_I\left(1-e^{-\eta_I\max(0,|d_t|-J)}\right)
\]

\[
I'(p)=A_I(d_t)\,I(p)
\]

where J is the configurable leap threshold, rho_I is the maximum attenuation, and eta_I is its growth rate. Validate 0 <= rho_I <= 1. As the preceding leap becomes larger, A_I decreases toward 1-rho_I.

Stepwise-motion preference:

\[
T(p)=e^{-\alpha|p-p_t|}
\]

Leap compensation must grow, not shrink, as the preceding leap becomes larger. Define its activation:

\[
H(d_t)=
\begin{cases}
0 & |d_t|<J\\
1-e^{-\beta(|d_t|-J)} & |d_t|\ge J
\end{cases}
\]

For each active tonal hypothesis k, define R_k(p_t,d_t) as the set of candidate pitches one adjacent diatonic scale degree in the opposite direction from the preceding leap. In common diatonic modes these returns usually span one or two semitones. If tonal confidence is too low or no compatible diatonic adjacent pitch is available, use the fallback semitone offsets {1,2} in the opposite direction.

Define the proximity to a gradual return:

\[
V(p)=\max_{s\in\mathcal S(p_t,d_t)}
e^{-\gamma|(p-p_t)+\operatorname{sign}(d_t)s|}
\]

where S contains the permitted one- or two-semitone opposite-direction offsets, preferably those that are adjacent scale degrees under active tonal hypotheses.

Then:

\[
L(p)=H(d_t)V(p)
\]

This gives a stronger return tendency after a larger leap while favoring a gradual diatonic step rather than a strict one-semitone chromatic reversal. It remains a calibrated heuristic, not a universal law of melody.

Rhythmic continuity:

\[
R(r)=e^{-\delta|\log_2(r/r_t)|}
\]

Use exact rational comparisons to determine ratios; floating point may be used for scoring after exact validity checks. Rests and zero-duration input must be handled explicitly.

For note candidates:

\[
M_{note}(x)=a_I I'(p)+a_T T(p)+a_L L(p)+a_R R(r)
\]

with nonnegative coefficients summing to one.

For rest candidates, pitch-only terms I', T, and L are inapplicable. Do not score a rest as though it had a MIDI pitch. Evaluate rest timing through rhythmic continuity and explicit phrase/rest propensity. Renormalize only the applicable configured terms or use a separately configured rest score; document which rule is used and expose the result through the Micro contribution.

### 5.2 Layer 2 — Phrase and tonal gravity

Do not infer a single key prematurely. Maintain a set of competing key/mode hypotheses k.

Tonal evidence must use exponential forgetting so recent notes can outweigh stale evidence after a modulation. Let delta_t_i be the elapsed notated musical time between observation i and the current analysis point, measured in whole-note units or one consistently defined metric-time unit.

\[
K(k)=K_{prior}(k)+
\sum_{i=1}^{N}q_i e^{-\lambda\Delta t_i}h_k(p_i)
+\eta_h H_k(\text{harmonic\_hint})
\]

where:
- q_i is a configurable evidence weight (including duration and metric relevance);
- lambda is the configurable tonal-memory decay rate;
- h_k measures compatibility of the observed pitch with key/mode hypothesis k;
- K_prior is an optional prior, including an optional key-signature hint;
- H_k evaluates optional chord-tone and bass evidence;
- eta_h is the configurable harmonic-hint strength.

A Rest has no pitch evidence and must not enter the pitch-evidence sum. It may still affect phrase and metric context. Harmonic hints are optional; when absent, H_k contributes zero.

Normalize hypotheses:

\[
P(k)=\frac{e^{K(k)/\tau}}{\sum_j e^{K(j)/\tau}}
\]

where tau > 0 is configurable. Use a numerically stable softmax implementation. Track normalized entropy:

\[
U=-\frac{\sum_k P(k)\log P(k)}{\log|\mathcal K|}
\]

with explicit handling of a one-hypothesis set. U near 1 indicates diffuse tonal evidence; U near 0 indicates a concentrated hypothesis.

#### Metric- and tension-dependent stability attraction

Stability must not force tonic or dominant notes on every weak beat. Compute a bounded landing strength from metric accent and normalized candidate duration:

\[
\mu(m,r)=\operatorname{clamp}
\left(
\mu_0+\mu_m A(m)+\mu_r D(r),0,1
\right)
\]

where A(m) is normalized metric-accent strength from TimeSignature and pulse_grouping, and D(r) is a bounded normalized duration factor.

Let sigma_k(p) be the mode-aware stability of pitch p under hypothesis k, including optional harmonic-hint evidence. Let b_k(p) be a less directive baseline compatibility (for example scale membership or a configurable neutral stability). Then:

\[
G_s(p,m,r)=
\sum_kP(k)
\left[
\mu(m,r)\sigma_k(p)
+(1-\mu(m,r))b_k(p)
\right]
\]

On weak metric positions and short durations, mu is lower, so tonic/dominant attraction is softened. On phrase landings, strong beats, and longer durations, stability becomes more influential.

Resolution is a separate term:

\[
G_{res}(x)=\operatorname{resolve}
(x,\text{recent tension state},\text{harmonic\_hint})
\]

It evaluates whether a candidate resolves a detected tendency (for example a leading tone, suspension, or configured voice-leading pattern). Tension should increase reward only for a candidate that actually resolves it; it must not globally reward tonic notes without regard to context.

Gravity layer:

\[
G(x)=g_1G_s(p,m,r)+g_2G_{landing}(x)+g_3G_{res}(x)
\]

where G_landing evaluates phrase-boundary and long-note landing behavior without duplicating raw metric accent already applied in mu. Coefficients are nonnegative and sum to one. The implementation must document the separation between stability attraction and landing reward to avoid double-counting.

### 5.3 Layer 3 — Context and memory

A useful musical memory must recognize more than exact semitone interval strings. Store and compare:

1. exact signed chromatic intervals;
2. signed diatonic scale-degree steps under each active tonal hypothesis;
3. melodic contour (-1, 0, +1);
4. transposed or repeated motif continuations;
5. exact rhythmic ratios.

For a matched motif, define:

\[
E_{chrom}=
\frac{\text{matching chromatic interval positions}}
{\text{motif length}}
\]

\[
E_{dia}=
\frac{\text{matching diatonic step positions}}
{\text{motif length}}
\]

\[
E_{contour}=
\frac{\text{matching contour positions}}
{\text{motif length}}
\]

Diatonic-step matching is evaluated under active key/mode hypotheses, weighted by P(k). This allows a sequence such as C-D-E to match a later D-E-F by its diatonic step pattern and rising contour, even though its exact chromatic semitone intervals are not identical.

Transposition matching compares the interval/degree patterns, then verifies a consistent pitch offset:

\[
p'_i=p_i+\Delta
\]

The inferred offset must remain consistent across the matched span. A partial or ambiguous match receives a lower score.

Rhythmic-pattern similarity:

\[
Q(r)=\max_{m\in\mathcal M_r}
\operatorname{clamp}
\left(1-\frac{D(r,m)}{D_{max}},0,1\right)
\]

where D is a configured normalized distance over exact rational duration ratios. Empty memory is neutral, not a false match.

Memory layer:

\[
C(x)=c_1E_{chrom}
+c_2E_{dia}
+c_3E_{contour}
+c_4E_{transposition}
+c_5Q(r)
\]

with nonnegative coefficients summing to one. Penalize accidental short matches through minimum motif length, specificity, and bounded recency weighting. Store motif evidence so a debug explanation can identify which previous span caused the score.

### 5.4 Combined ranking and confidence

Weighted score:

\[
S_i=w_1M_i+w_2G_i+w_3C_i
\]

Normalized candidate-set score:

\[
P_i=\frac{e^{S_i/\tau_s}}{\sum_{j=1}^{N}e^{S_j/\tau_s}}
\]

This is a softmax-normalized ranking over the generated candidate set. It is **not automatically a calibrated real-world probability**. The output field confidence must be documented as candidate-set confidence until calibration is evaluated against held-out musical corpora.

For exact explainability, expose the weighted contributions w_1M_i, w_2G_i, and w_3C_i. The optional debug flag may add textual rule explanations, but it must not disable numerical breakdowns.

## 6. Gap / Infill objective

Let X=(x_1,...,x_m) be a candidate sequence with exact durations and budget B.

Hard duration condition:

\[
\sum_{i=1}^{m}\operatorname{duration}(x_i)=B
\]

Sequence objective:

\[
S_{gap}(X)=
\sum_{i=1}^{m}S(x_i)
+\lambda_LJ_L(X,L)
+\lambda_RJ_R(X,R)
\]

where J_L and J_R score melodic, rhythmic, tonal, and metric compatibility at the two boundaries. The exact budget and structural constraints are hard filters, not soft score terms.

The three layer contributions are aggregated over the complete sequence using a documented length-normalization rule. The same aggregation rule is applied to every candidate in one Gap call. Softmax confidence is calculated across complete candidate sequences.

Use a bounded deterministic beam search or dynamic-programming formulation. Avoid enumerating an unbounded Cartesian product of pitches and durations. Candidate order and tie-breaking must be stable across runs and platforms for identical inputs and parameters.

## 7. Finite candidate generation and deterministic enharmonic spelling

### 7.1 Finite candidate set at each Forward step

Candidate generation occurs before scoring and must return a finite, deduplicated list.

For the next onset, construct candidate sounding pitches from:

1. **Configured ambitus window:** all permitted MIDI pitches within the configured interval below and above the latest sounding note, clipped to global MIDI bounds.
2. **Memory continuations:** pitch values proposed by matched exact-chromatic, diatonic-step, contour, and transposed motifs, provided they satisfy global MIDI bounds.
3. **Harmonic suggestions:** optional chord tones and configured bass-related suggestions from harmonic_hint, provided they lie inside global MIDI bounds. These are additions, not hard filters.
4. **Tonal candidates:** optional scale-degree pitches from active key/mode hypotheses, including chromatic candidates when the configuration permits them.
5. **Rests:** one rest candidate for each permitted duration when include_rests is enabled.

Pair each pitch candidate with the finite configured duration_vocabulary. Add rest-duration candidates separately. Candidate generation must:
- deduplicate by event type, sounding pitch, and exact rational duration;
- preserve one deterministic spelling per sounding pitch;
- cap pitch and event candidate counts;
- apply exact onset, measure-boundary, tie, and duration validity checks before scoring;
- sort candidates using a stable key (event type, MIDI pitch, rational duration numerator/denominator, then spelling order).

If memory or harmonic hints propose pitches outside the configured MIDI bounds, reject them deterministically and expose the rejection reason in debug mode.

For Gap mode, use the same generator at every search step, with remaining exact budget and right-boundary constraints applied as additional hard filters.

### 7.2 Deterministic SpelledPitch assignment

Candidate generation first enumerates sounding pitches. Then a spelling pass assigns one SpelledPitch to each note candidate.

Rules, in order:

1. Select the dominant key/mode hypothesis. If multiple hypotheses tie, use a documented canonical key/mode ordering; never depend on container iteration order.
2. If the sounding pitch belongs to the selected scale, use the scale's letter-degree spelling and the required accidental.
3. For a chromatic pitch between diatonic scale tones, use melodic direction and voice-leading function:
   - ascending chromatic approach generally prefers the raised spelling of the preceding scale degree (sharp);
   - descending chromatic approach generally prefers the lowered spelling of the following scale degree (flat).
4. If harmonic_hint supplies a relevant chord spelling or bass spelling that gives a coherent functional interpretation, use it as a secondary tie-break.
5. If direction and harmonic evidence do not resolve the spelling, prefer the spelling requiring the smallest alteration under the dominant key signature; then apply a fixed canonical tie-break (letter order C-D-E-F-G-A-B, accidental order double-flat through double-sharp).
6. Preserve the sounding MIDI value and verify that the assigned spelling converts back to exactly that MIDI value.

The spelling decision and the evidence used should be available in debug explanations. Enharmonic spelling must not change the sounding pitch score.

## 8. Tension output

The engine should expose a separate bounded tension/attraction measure derived from:
- unresolved tonal tendencies;
- melodic interval displacement;
- phrase position and metric expectation;
- rest and phrase-boundary context;
- harmonic evidence, when supplied by IDSR.

Do not equate pitch-class dissonance alone with musical tension. The same note may be stable or unstable depending on harmonic and phrase context.

## 9. Mathematical and musical edge cases

| Case | Risk | Required treatment |
|---|---|---|
| Abrupt modulation | Old key dominates new evidence | Competing key hypotheses, exponential decay, and change-point evidence |
| Chromatic melody | Out-of-scale notes are suppressed | Explicit chromatic evidence and mode-aware hypotheses |
| Modal music | Major/minor assumptions misclassify gravity | Support modal profiles independently of key signature |
| Syncopation | Strong-beat landing heuristic becomes rigid | TimeSignature grouping, separate pulse/accent/onset, and metric-dependent stability |
| Anacrusis | First event receives incorrect metric phase | Explicit pickup/phase-unknown state |
| Enharmonic spelling | C-sharp and D-flat collapse | Preserve written spelling alongside sounding pitch; deterministic spelling rules |
| Polyphony | Voices are mixed into a false melody | Monophonic v1; optional harmonic_hint only; IDSR separates voices |
| Tempo changes | Duration ratios drift | Represent notated duration independently from performed time/tempo |
| Ties and rests | Event count is confused with onset count | Explicit Note/Rest event type and tie validation |
| Sparse prefix | False certainty after two or three notes | Maintain uncertainty and multiple hypotheses |
| Motif coincidence | Short accidental pattern is over-recognized | Minimum motif length, specificity, recency, and match diagnostics |
| Rational overflow | Exact arithmetic silently wraps | Checked arithmetic and explicit errors |
| Search explosion | Gap mode exceeds runtime budget | Bounded candidate sets, beam width, event count, and complexity diagnostics |
| Meter ambiguity | 6/8 or compound meter receives wrong accents | Explicit pulse_grouping or declared conventional inference |

## 10. Testing and performance contract

CLI harness should measure:
- Forward Top-1 and Top-3 accuracy, predicting from the second observed event onward; rests are events but are not pitch targets.
- Gap exact-sequence match and event-level Top-K recall, with exact budget validation.
- Separate fixture groups: diatonic, chromatic, modal, syncopated, modulation, sequences, repeated motifs, rests, ties, and optional harmonic hints.
- Candidate generator determinism, deduplication, and bound enforcement.
- Enharmonic spelling consistency and deterministic tie-breaks.
- Latency p50, p95, and p99, not only mean.
- Deterministic output repeatability.
- Exact rational arithmetic and overflow behavior.
- Confidence calibration separately from ranking accuracy.

The target of less than 1 ms per Forward step is a benchmark objective, not a hardware-independent guarantee. Report hardware, compiler, optimization flags, context length, candidate count, and latency percentiles.

For v1, prioritize clean STL code and avoid unnecessary allocations. Reserve vector capacity where expected sizes are known, keep motif storage bounded, reuse working buffers where it improves measured performance, and make verbose explanation construction optional through debug_explanations. Do **not** promise zero dynamic allocations while the public result and context models use std::vector, std::deque, or nested containers. Strict zero-allocation behavior is a later optimization target only if profiling proves it necessary after predictive accuracy is validated.

## 11. Decisions carried into implementation

The following decisions are now settled for v1:
1. Monophonic melodic prediction.
2. Optional harmonic_hint containing chord tones and/or bass evidence.
3. Explicit Note and Rest event types.
4. Explicit TimeSignature with optional pulse grouping.
5. Separate PredictionResult and GapPredictionResult return contracts.
6. C-first Letter enum order and deterministic enharmonic spelling.
7. Exponential tonal evidence forgetting.
8. Leap compensation that grows with leap size and favors gradual diatonic return.
9. Memory matching across chromatic intervals, diatonic steps, contour, transposition, and rhythm.
10. Finite, bounded, deterministic candidate generation.
11. No zero-allocation promise in v1; optimize based on profiling after accuracy validation.

Remaining implementation parameters to finalize during header/tests work:
- default duration vocabulary and supported tuplets;
- default key/mode hypothesis set and spelling tables;
- exact metric-accent inference when pulse_grouping is omitted;
- corpus fixtures and expected benchmark thresholds;
- precise aggregation normalization for multi-event Gap scores.

**The architecture is approved for the next phase. Full engine implementation remains deferred until the headers and baseline tests are reviewed.**
