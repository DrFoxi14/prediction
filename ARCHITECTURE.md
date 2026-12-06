# Deterministic Musical Prediction Core
## Architecture Proposal — v0.3

**Status:** Initial C++17 implementation and test suite authored; CI workflow configured, execution not yet verified.  
**Language:** C++17, standard library only.  
**Core input:** Sound-event sequence plus exact musical time.  
**Modes:** Forward real-time prediction and bounded Gap / Infill.  
**Design:** Deterministic, mathematically explicit, explainable, and online-adaptive. No machine learning.

---

## 1. Core boundary: sound and exact time only

The prediction core models musical events as heard in a stream. It does not model staff notation, written note spelling, enharmonic identity, bar numbers, ties, or notation-system details. Those belong in optional external adapters and must not be dependencies of any core header.

A sustained note crossing a notated barline is one continuous event with its actual duration. It is not split by the core.

All event times are exact rational values expressed in **quarter-note beats**. For example, a quarter note has duration 1, an eighth note 1/2, a dotted quarter 3/2, and a whole note 4. Onset is absolute musical time from the beginning of the supplied stream.

### 1.1 MusicalEvent

~~~cpp
enum class EventType : std::uint8_t {
	Note,
	Rest
};

struct MusicalEvent {
	EventType type = EventType::Note;
	std::optional<std::int16_t> midi_pitch;

	Rational onset{0, 1};
	Rational duration{1, 1};

	std::uint8_t velocity = 0;
};
~~~

Invariants:

- Note: midi_pitch is present and in [0,127]. Velocity is in [0,127].
- Rest: midi_pitch is std::nullopt and velocity is zero.
- onset is a canonical, nonnegative Rational.
- duration is a canonical, strictly positive Rational.
- onset + duration must also be representable by checked Rational addition; events whose end overflows are rejected.
- No meter is required to validate or use an event.
- There are no measure indices or tie flags in the core event.
- Event matching for prediction surprise ignores velocity, but uses event type, pitch, onset, and duration.

### 1.2 Rational

Rational stores signed 64-bit numerator and denominator. Every valid denominator is strictly positive and stored values are canonical (reduced by GCD; zero is 0/1).

All operations that can overflow return an explicit failure status and leave the output unchanged. Comparisons reject invalid denominators. Do not compare fractions through unchecked cross-products.

The unsigned magnitude helper must handle INT64_MIN without negating it:

\[
\operatorname{umag}(x)=
\begin{cases}
\operatorname{uint64}(0ULL-\operatorname{uint64}(x)), & x<0\\
\operatorname{uint64}(x), & x\geq0
\end{cases}
\]

### 1.3 Optional hints

Hints improve inference but are never prerequisites.

~~~cpp
struct MeterHint {
	std::uint8_t numerator = 4;
	std::uint8_t denominator = 4;
	std::vector<std::uint8_t> pulse_grouping;
};

struct HarmonicHint {
	std::vector<std::int16_t> chord_tones;
	std::optional<std::int16_t> bass_midi_pitch;
	double strength = 1.0;
};
~~~

MeterHint communicates a meter and optional grouping of denominator-note units. Example: 6/8 with grouping {3,3}. The equivalent measure length in core beats is numerator * 4 / denominator.

HarmonicHint carries sounding MIDI pitches only. It can provide chord tones, a bass, or both. Its absence does not disable harmonic inference.

The core must work with neither hint by inducing pulse, metric hierarchy, tonal hypotheses, and harmonic function from the event stream.

### 1.4 Public core headers

- pitch.hpp — MIDI range and pitch-class helpers only.
- rhythm.hpp — exact Rational arithmetic and optional MeterHint.
- event.hpp — notation-free MusicalEvent.
- tonality.hpp — key/mode hypotheses, harmonic function, and pulse state.
- memory.hpp — bounded deterministic multi-order suffix index.
- adaptation.hpp — base/effective layer weights and surprise records.
- context.hpp — event history, optional hints, tonal state, structural memory, effective weights, and last surprise.
- parameters.hpp — all scoring, induction, adaptation, and search parameters.
- prediction.hpp — Forward results and per-layer forecast distributions.
- infill.hpp — complete Gap candidate sequences.
- candidate_generator.hpp — finite deterministic event candidate generation.
- engine.hpp — read-only prediction and explicit observation contracts.

## 2. Four mechanisms and two prediction modes

The engine consists of three predictive scoring layers plus a fourth online adaptation mechanism.

1. **Micro / inertia:** local melodic motion, leap compensation, repetition control, rhythmic continuity, and rest propensity.
2. **Tonal gravity / harmony / pulse / phrase:** key-mode hypotheses, implicit harmonic function, pulse and meter induction, metric stability, phrase shape, and resolution.
3. **Structural memory:** bounded multi-order suffix matching over chromatic intervals, contour, and exact rhythmic ratios; diatonic sequences are projected dynamically under active tonal hypotheses.
4. **Online adaptation:** deterministic layer-specific surprise measurement and bounded effective-weight updates.

Both Forward and Gap use the same event model, layer evaluators, candidate generator, and deterministic tie-break rules.

## 3. Layer 1 — Micro / Inertia

Let p_t be the latest sounding MIDI pitch, d_t=p_t-p_(t-1) the previous melodic interval, p a candidate pitch, Δ=p-p_t, r_t the previous relevant note duration, and r the candidate duration.

### 3.1 Directional inertia

\[
I(p)=
\begin{cases}
0.5, & d_t=0\\
0, & d_t\ne0 \land p=p_t\\
1, & d_t\ne0 \land \Delta\ne0
\land \operatorname{sign}(\Delta)=\operatorname{sign}(d_t)\\
0, & \text{otherwise}
\end{cases}
\]

When d_t=0, every pitch candidate receives the same neutral inertia score 0.5; repeated pitches are not singled out.

### 3.2 Repetition-aware step preference

\[
T(p)=
\begin{cases}
r_{rep}, & p=p_t\\
e^{-\alpha(|p-p_t|-1)}, & |p-p_t|\geq1
\end{cases}
\]

r_rep is configured externally (example starting value 0.45). A repeated pitch does not receive the maximum step score.

### 3.3 Leap activation and gradual return

For configured threshold J >= 1:

\[
H(d_t)=
\begin{cases}
0, & |d_t|<J\\
1-e^{-\beta(|d_t|-J+1)}, & |d_t|\geq J
\end{cases}
\]

The threshold is inclusive: H is already positive when |d_t|=J.

V(p) is zero if p=p_t or the candidate continues in the same direction as d_t. Otherwise, V rewards a gradual reverse movement:

\[
V(p)=
\begin{cases}
0, & p=p_t\\
0, & \operatorname{sign}(\Delta)=\operatorname{sign}(d_t)\\
\max_{s\in\mathcal S}e^{-\gamma||\Delta|-s|}, & \text{otherwise}
\end{cases}
\]

S contains one- or two-semitone reverse steps. When active tonal hypotheses are available, use pitch-class scale adjacency under those hypotheses; otherwise use the configured one- and two-semitone fallback. The set is finite and deterministic.

Combine inertia and compensation using disjoint support:

\[
M_{dir}(p)=
(1-\rho_IH(d_t))I(p)+H(d_t)V(p)
\]

rho_I is configurable in [0,1]. There is no separate additive leap-recovery weight and no fixed ceiling on ordinary same-direction motion.

### 3.4 Rhythmic continuity and pulse-group completion

The duration continuity term is:

\[
R_{ratio}(r,r_t)=e^{-\delta|\log_2(r/r_t)|}
\]

Let d_g be the remaining duration from the candidate onset to the end of the current inferred or hinted pulse group, and L_g the full group duration. For known group boundaries:

\[
C_{group}(r)=e^{-\kappa|r-d_g|/L_g}
\]

If no reliable group boundary is available, C_group is a configurable neutral score. Then:

\[
R(r,\text{pulse})=
(1-\omega_g)R_{ratio}(r,r_t)+
\omega_gC_{group}(r)
\]

This rewards duration patterns that complete a pulse group. For example, after a dotted quarter occupying 3/2 beats in a 2-beat group, an eighth note of 1/2 beat completes the group naturally. All group positions and durations are exact Rational values until scoring.

### 3.5 Note and Rest scores

For a Note:

\[
M_{note}(x)=a_{dir}M_{dir}(p)+a_TT(p)+a_RR(r,\text{pulse})
\]

with nonnegative a_dir, a_T, a_R summing to one.

For a Rest, define:

\[
P_{rest}=
r_0+r_w(1-A)+r_bB+r_pQ_{rest}
\]

where:
- A is normalized pulse accent strength at the predicted onset;
- B is phrase-boundary strength;
- Q_rest is the bounded recent rest-pattern match;
- r_0, r_w, r_b, r_p are nonnegative configurable weights summing to one.

Clamp P_rest to [0,1]. Then:

\[
M_{rest}(r,\text{pulse})=
a_{rr}R(r,\text{pulse})+
a_{rp}P_{rest}
\]

where a_rr and a_rp are nonnegative and sum to one. Rest candidates never receive pitch, interval, or tonal-pitch scores.

## 4. Layer 2 — Tonality, implicit harmony, pulse, and phrase

### 4.1 Pulse and meter induction

With MeterHint, use its numerator, denominator, and pulse_grouping when supplied. If grouping is absent, apply deterministic conventional grouping rules. When all inferred groups are equal to the configured compound group size (for example 6/8 with {3,3}), beat_period is the full group duration in quarter-note beats; otherwise it is one denominator-note unit. Explicit grouping is recommended for unusual meters.

Without MeterHint, estimate pulse from the stream:

1. Compute exact inter-onset intervals (IOIs) between consecutive attacks.
2. Generate a finite set of candidate beat periods from IOIs divided by configured integer subdivisions.
3. Score each period by how consistently IOIs form near-integer multiples and by agreement with duration accents and velocity accents.
4. Favor a stable period across a bounded recent history; apply configurable recency decay.
5. Derive phase and a metric hierarchy from the selected period and recurring accent pattern.
6. If several pulse candidates remain tied within configured tolerance, preserve low confidence rather than selecting a fictitiously certain meter.

Candidate generation, quantization tolerance, subdivision limit, and tie-breaking are explicit parameters. All onset/IOI arithmetic remains Rational; tolerances are used only in the comparison/scoring stage.

### 4.2 Phrase arc

The current phrase tracker exposes phrase-boundary strength in [0,1] using explicit Rest duration, gaps between sounding attacks, and configurable symmetry periods over recent attack counts. It does not yet compare phrase contours or rhythmic profiles, and it does not infer a full phrase grammar. Symmetry is evidence, not a hard assumption: asymmetric, through-composed, or irregular phrases remain valid.

### 4.3 Tonal hypotheses with normalized evidence

Maintain competing key/mode hypotheses k using sounding pitch classes only. No written spelling or key-signature assumption is required.

For note observation i, let:
- r_i be its exact duration converted to a bounded scoring value;
- A_i be its normalized metric accent;
- q_i=r_i(1+\xi A_i), with configurable xi;
- Δt_i be elapsed musical time since that observation;
- h_k(p_i) be the compatibility of pitch p_i with hypothesis k.

Let W_prior be positive prior mass and K_prior(k) the configured prior evidence. The normalized evidence is:

\[
\bar K(k)=
\frac{
K_{prior}(k)+
\sum_{i=1}^{N}q_ie^{-\lambda\Delta t_i}h_k(p_i)
}{
W_{prior}+\sum_{i=1}^{N}q_ie^{-\lambda\Delta t_i}
}
+\eta_hH_k(\text{harmonic\_hint})
\]

Rests contribute no pitch evidence. The optional harmonic term is zero when no HarmonicHint exists. q_i is duration- and accent-weighted so many short subdivisions do not dominate merely by event count. Division by total decayed mass prevents evidence magnitude from growing without bound.

Normalize with a numerically stable softmax:

\[
P(k)=\frac{e^{\bar K(k)/\tau}}{\sum_j e^{\bar K(j)/\tau}}
\]

Track normalized entropy:

\[
U=
\begin{cases}
1, & \text{no usable tonal hypotheses}\\
0, & |\mathcal K|=1\\
-\dfrac{\sum_kP(k)\log P(k)}{\log|\mathcal K|}, & \text{otherwise}
\end{cases}
\]

U is tonal uncertainty, not musical tension.

### 4.4 Implicit harmonic function

The current implementation maps the latest sounding pitch to a scale degree under the dominant key/mode hypothesis and assigns a compact functional role (Tonic, Predominant, Dominant, or Unknown). Candidate roles are scored with a configurable transition matrix. This is a compact functional-role estimate, not a probability distribution over chords and not a full probabilistic chord-progression tracker. An optional HarmonicHint refines chord-tone and bass compatibility but does not replace melodic inference or hard-filter candidate notes.

TonalState stores the current harmonic-function estimate (scale degree, functional role, and confidence), a key/mode distribution, entropy U, an optional leading-tone or fourth-to-third tendency, and PulseState. A leading-tone tendency is created only when the active mode's seventh degree lies the configured semitone distance below tonic. The harmonic transition matrix is explicit in GravityParameters; no transition preference is hidden in code.

### 4.5 Metric- and duration-aware stability

Let A be normalized metric accent at the candidate onset and D(r) a bounded duration-strength value. Define:

\[
\mu(r,\text{pulse})=
\operatorname{clamp}
(\mu_0+\mu_AA+\mu_DD(r),0,1)
\]

For each key/mode hypothesis k, let sigma_k(p) be mode-aware tonal stability and b_k(p) a less directive baseline compatibility.

\[
G_s(p,\text{pulse},r)=
\sum_kP(k)
\left[
\mu(r,\text{pulse})\sigma_k(p)
+(1-\mu(r,\text{pulse}))b_k(p)
\right]
\]

Weak beats and short durations reduce stability attraction. Stronger metric positions and longer durations allow greater attraction toward stable degrees.

### 4.6 Resolution and final gravity score

Let TendencyState store the active unresolved tendency, its strength, and an optional target pitch class/scale degree. The resolution score is:

\[
G_{res}(x)=
\operatorname{clamp}
(\operatorname{resolve}(x,\text{TendencyState},\text{HarmonicHint}),0,1)
\]

A candidate is rewarded only when it resolves a detected tendency. A stable pitch alone does not receive an automatic resolution bonus.

Gravity has exactly two orthogonal terms:

\[
G(x)=g_sG_s(p,\text{pulse},r)+g_{res}G_{res}(x)
\]

with nonnegative g_s and g_res summing to one. There is no additional landing term: metric accent and duration already affect G_s.

### 4.7 Explicit tension in [0,1]

Let:
- S_last be expected tonal/harmonic stability of the latest sounding note under P(k);
- U_res be the normalized strength of unresolved harmonic tendency;
- d_last be the latest melodic interval in semitones;
- J be the configured leap threshold;
- D_max be a positive configured displacement range.

\[
L_{disp}=
\operatorname{clamp}
\left(
\frac{\max(0,|d_{last}|-J+1)}{D_{max}},0,1
\right)
\]

\[
\operatorname{tension}=
t_s(1-S_{last})+
t_uU_{res}+
t_lL_{disp}
\]

t_s, t_u, t_l are nonnegative configurable coefficients summing to one. Clamp the final result to [0,1]. With no previous sounding note, L_disp=0. Rests do not create melodic displacement; the tendency tracker may preserve or decay U_res according to its configured time decay.

## 5. Layer 3 — Multi-order structural memory

Use a bounded deterministic multi-order suffix matcher (suffix trie/index), not independent flat motif lists.

The indexed structural token records:
- event type;
- signed chromatic interval when both adjacent events are Notes;
- melodic contour (-1, 0, +1);
- exact Rational duration ratio to the preceding event.

The index retains bounded occurrence positions and searches multiple suffix orders up to configured maximum order. Edges are stored and traversed in deterministic order. Maximum nodes, occurrences, order, and retained history are explicit parameters. The index is rebuilt from the retained history after each observed event.

Diatonic degree sequences are **not stored** in the index. When there is no dominant tonal hypothesis, memory queries the suffix trie directly using the structural tokens. When a dominant key/mode hypothesis exists, the current implementation scans the bounded retained history and projects matching note sequences dynamically under that single dominant hypothesis. It does not yet probability-weight projections over all competing key/mode hypotheses. This lets a sequence match a transposition by scale degree even when its chromatic intervals differ, but the result is conditional on the dominant hypothesis.

Memory evaluates:
- exact motif recurrence;
- chromatic transposition: p'_i=p_i+Δ_semi, with Δ_semi != 0;
- diatonic sequence transposition under the dominant active k: deg'_i=deg_i+Δ_deg (wrapped within the seven scale degrees), with Δ_deg != 0;
- contour similarity;
- exact rhythmic-ratio similarity.

Combine exact and transposed motif-family matches through max to avoid rewarding the same recurrence twice:

\[
E_{motif}=
\max(E_{exact},E_{chromatic\_transposed},E_{diatonic\_transposed})
\]

Let Q_rhythm be a bounded similarity from exact Rational duration-ratio distance and configured rhythm_distance_max. Let E_contour be the fraction of matching contour positions. Then:

\[
C(x)=c_mE_{motif}+c_cE_{contour}+c_rQ_{rhythm}
\]

with nonnegative weights c_m, c_c, c_r summing to one. Apply configurable exponential recency decay and minimum motif length. CandidatePrediction exposes the three raw layer scores and their weighted contributions. The current text explanations identify the scoring layer, but do not yet report a motif occurrence index or a detailed match trace.

## 6. Mechanism 4 — Online deterministic adaptation

### 6.1 Prediction receipt and read-only prediction

predict_next() is strictly read-only: it does not mutate MusicalContext, adaptation state, caches, or a hidden pending-prediction slot.

Therefore, the actual event must be paired explicitly with the PredictionResult produced for the preceding context:

- the first event may be ingested with observe(event), because no preceding forecast exists; this bootstrap overload is valid only for an empty history;
- subsequent scored events use observe(actual_event, previous_prediction).

PredictionResult contains a context_revision. observe(actual_event, previous_prediction) rejects stale forecasts whose context_revision does not match MusicalContext.revision. Every state-changing hint setter and reset also advances revision. A reset does not reuse the previous revision, preventing an old forecast receipt from being accepted against a newly bootstrapped context.

The normal online cycle is:

~~~cpp
engine.observe(first_event);

while (stream_has_next()) {
	PredictionResult forecast = engine.predict_next();
	MusicalEvent actual = read_next_event();
	engine.observe(actual, forecast);
}
~~~

### 6.2 Per-layer surprise

Each PredictionResult carries a finite normalized forecast distribution for each layer (Micro, Gravity, Memory), over the same bounded candidate-event set.

For actual event a and forecast event c, define deterministic similarity:
- zero if EventType differs;
- for Notes, a pitch-distance factor exp(-k_p * |midi_a-midi_c|);
- a duration factor exp(-k_d * |log2(duration_a/duration_c)|);
- an onset factor exp(-k_o * |onset_a-onset_c| / time_scale).

For Rests, omit the pitch factor. Velocity is not part of forecast matching. All k and time_scale values are configured and validated.

For layer l with candidate probabilities P_l(c):

\[
e_l=
\operatorname{clamp}
\left(
1-\max_c[P_l(c)\operatorname{similarity}(a,c)],0,1
\right)
\]

This gives Micro, Gravity, and Memory surprise values in [0,1]. Aggregate last_surprise is their arithmetic mean. A lower value means that layer anticipated the actual event more accurately.

### 6.3 Bounded effective-weight update

Let w_l(t) be the current effective weight, e_l the surprise, eta the configured adaptation_rate, and w_min/w_max the configured bounds.

\[
u_l=
(1-\eta)w_l(t)+
\eta\left[w_{min}+(w_{max}-w_{min})(1-e_l)\right]
\]

Project u onto the bounded simplex:

\[
\mathbf w(t+1)=
\arg\min_{\mathbf z}
\sum_l(z_l-u_l)^2
\]

subject to:

\[
\sum_l z_l=1,\qquad
w_{min}\le z_l\le w_{max}
\]

Require 3*w_min <= 1 <= 3*w_max. Use deterministic active-set projection with fixed layer order Micro, Gravity, Memory. The result is bounded, normalized, and independent of container iteration order.

The base layer weights initialize the effective weights after normalization and the same bounded-simplex projection. MusicalContext stores effective_weights, per-layer last_surprise, aggregate last_surprise, a validity flag, and revision. PredictionResult exposes the same effective weights and surprise snapshot, plus the revision used to create its forecasts.

This is deterministic online adaptation of explicit scoring weights, not model training.

## 7. Forward mode and Gap / Infill mode

### 7.1 Forward

- observe(event) ingests a bootstrap/unscored event.
- observe(actual_event, previous_prediction) evaluates the previous per-layer forecasts, updates surprise and effective weights, then appends the event.
- predict_next() is read-only and returns deterministic Top-K candidates.
- Each candidate exposes raw_layers, weighted contributions, and raw combined score.
- PredictionResult exposes effective_weights, per-layer forecasts, tension, tonal_uncertainty, last_surprise, and context_revision.
- Stable sorting uses score descending, then event type, MIDI pitch (Rest ordered explicitly), exact duration, and exact onset.

### 7.2 Gap / Infill

Gap accepts left context, right context, an exact Rational duration budget B, and exact Rational onset of the gap. It returns complete candidate sequences of MusicalEvent and never modifies source data or engine history.

Hard constraint:

\[
\sum_{i=1}^{m}\operatorname{dur}(x_i)=B
\]

Duration-weighted objective:

\[
S_{gap}(X)=
\frac{1}{B}\sum_{i=1}^{m}
\operatorname{dur}(x_i)S(x_i)
+\lambda_LJ_L(X,L)
+\lambda_RJ_R(X,R)
\]

The same duration-weighted average is applied independently to raw_layers and weighted contributions:

\[
M_{gap}=\frac{1}{B}\sum_i\operatorname{dur}(x_i)M(x_i)
\]

and equivalently for Gravity, Memory, and each weighted contribution.

Boundary terms are reported separately and added to raw_score using explicit left_boundary_weight and right_boundary_weight. They must not be falsely attributed to one of the three layers.

All duration sums and ratios are formed with checked Rational arithmetic before conversion to floating point for scoring. Splitting one event into multiple equivalent shorter events must not automatically improve the score.

Use bounded deterministic beam search. Beam width, maximum missing events, candidates per step, and candidate event vocabulary are explicit parameters. Exact budget is a hard constraint; never silently relax it. Gap confidence is normalized across complete sequences, not individual notes.

## 8. Parameter contract

Every behavior-defining scalar, weight, tolerance, vocabulary, and search bound is declared in parameters.hpp.

- **LayerWeights:** base Micro, Gravity, Memory weights.
- **MicroParameters:** directional_weight, step_weight, rhythmic_weight, repetition_step_score, step/leap/return coefficients, recovery-step vocabulary, neutral scores, metric phase tolerance, inertia attenuation, rhythmic ratio decay, pulse-group completion weight/decay, Rest rhythm/propensity weights, recent Rest-pattern window, and Rest propensity coefficients.
- **GravityParameters:** stability_weight, resolution_weight, tonal-memory decay, metric evidence weight, prior mass, tonal temperature, harmonic-hint weights and compatibility scores, per-degree stability table, in/out-of-scale baselines, duration evidence bounds, metric-accent values/tolerance, harmonic-function transition matrix, tendency thresholds/strengths, pulse-induction controls, compound-pulse grouping size, phrase-symmetry controls, tension weights, and leap displacement range.
- **MemoryParameters:** motif/contour/rhythm weights, neutral score, rhythm_distance_max, recency decay, minimum/maximum motif order, maximum nodes, occurrences, and retained history.
- **AdaptationParameters:** adaptation_rate, effective_weight_min, effective_weight_max, pitch/duration/onset surprise decay, and onset time scale.
- **CandidateGeneratorParameters:** MIDI bounds, ambitus window, fallback pitch, default note velocity, non-empty exact duration_vocabulary, Rest/harmonic inclusion, configurable rest_candidate_fraction, and finite pitch/event caps. The generator prioritizes the current pitch center and HarmonicHint chord/bass pitches, then fills by distance from the center. When Rest generation is enabled, max_event_candidates must be at least two so the generator can reserve capacity for both Notes and Rests.
- **InfillParameters:** left/right boundary weights, empty/Rest boundary scores, preferred boundary interval, boundary decay, beam width, maximum missing events, and per-step candidate cap.
- **EngineParameters:** layer weights, scoring_temperature, all sub-parameter structs, Top-K, and optional textual debug explanations.

The default duration vocabulary is expressed in quarter-note beats and contains valid positive canonical rationals, for example: 4, 2, 3/2, 1, 3/4, 1/2, 1/4, 1/3.

Validation rejects non-finite parameters, invalid ranges, invalid weight sums, infeasible effective-weight bounds, empty or invalid duration vocabularies, and zero search limits before prediction starts.

## 9. Performance, determinism, and testing

- C++17 and STL only.
- Tabs for indentation throughout source and tests.
- No external ML/runtime dependencies.
- Candidate generation and suffix matching are finite and bounded.
- Stable ordering and tie-breaking must be identical for identical inputs and parameters.
- Avoid unnecessary allocations and reserve buffers where justified; no zero-allocation promise is made for v1.
- Forward target below 1 ms per step is a benchmark goal, not a hardware-independent guarantee.
- Benchmark p50, p95, and p99 with hardware, compiler, flags, history size, and candidate count recorded.

Automated contract and runtime tests verify:
- INT64_MIN handling in unsigned_magnitude;
- Rational normalization, invalid denominator rejection, checked add/multiply overflow, and rejection of event-end overflow;
- rejection of Note MIDI values below 0 or above 127;
- valid MusicalEvent input with no MeterHint or HarmonicHint;
- Rest invariants;
- valid and invalid TonalState distributions, dominant hypothesis, entropy, harmonic function, and pulse state;
- valid default EngineParameters, including non-empty exact duration vocabulary and feasible adaptation bounds;
- stale and post-reset PredictionResult revision rejection;
- rejection of empty or event-misaligned per-layer forecast distributions;
- distinct Forward and Gap result types;
- Gap candidates carry complete event sequences and exact total duration;
- candidate caps preserve Rest representation and at least one note when the configured capacity allows it, and reject a one-slot cap when both Notes and Rests are enabled;
- fallback pitch anchors the generator's ambitus without observed Notes; chord/bass hints receive candidate priority under a tight pitch cap;
- candidate generation filters events whose exact onset-plus-duration endpoint overflows Rational;
- compound-meter pulse period follows an equal grouping such as 6/8 {3,3};
- structural suffix lookup is exercised with Rest-only input;
- behavior-parameter validation rejects invalid metric accents and pulse tolerances.

The implementation is a deterministic baseline for the public contracts. The C++ source and tests have been authored, and the CI workflow is configured, but a successful build/test run has not yet been observed. It is not a calibrated musical model, and the latency goal above has not been benchmarked.


## 10. Implementation status and current limits

The source tree defines a C++17 library with three translation units; compilation has not yet been confirmed in an executed build:

- exact-time metric grouping and metric accent helpers;
- finite event candidate generation;
- Forward prediction, per-layer forecast distributions, explicit surprise updates, bounded-simplex weight adaptation, and exact-duration Gap search.

The tonal estimator evaluates the 84 tonic/mode combinations using sounding pitch classes, duration-weighted evidence, optional chord hints, normalized softmax probabilities, and normalized entropy. The current harmonic-function tracker uses a compact role-transition matrix and explicit leading-tone / fourth-degree tendency targets. The leading-tone target is gated on the active mode's seventh degree being the configured semitone below tonic. It is intentionally deterministic and does not learn hidden parameters.

Pulse induction evaluates a bounded set of subdivisions of recent inter-onset intervals. Duration and velocity accents contribute to candidate-period scoring. When a meter hint supplies no grouping, the grouping helper applies fixed conventional grouping rules; unusual meters should provide an explicit grouping.

Structural memory is retained in a bounded suffix trie. Motif evaluation checks repeated event-type, interval/contour, and rhythmic patterns against the bounded history, including chromatic and active-key diatonic transposition candidates. The current implementation queries the suffix trie for exact structural recurrences. When a dominant tonal hypothesis exists, it also scans the bounded retained history for dynamic key-relative comparisons. Diatonic projection currently uses only the dominant hypothesis, not a probability-weighted combination of all key/mode candidates. This path favors explainability over optimized indexing and has not yet been performance-profiled on long histories.

Gap search enforces the requested rational duration exactly. It explores only the configured duration vocabulary, candidate cap, beam width, and missing-event limit. A budget that cannot be represented by that vocabulary can correctly return no complete candidate; the budget is never silently rounded.

The runtime tests are defined to verify deterministic repeated forecasts, per-layer probability normalization, forecast revision receipts, rejection of stale/misaligned forecasts, bounded adaptation, candidate-cap Rest representation, Rest-only suffix indexing, compound-meter pulse, parameter validation, and exact-duration infill. A successful CI run is not yet available, and these tests do not measure musical accuracy against a reference corpus. Before using the engine for production transcription or composition, run the suite on a compiler-enabled environment, then evaluate it on a separate held-out dataset and tune only through explicit parameters.
