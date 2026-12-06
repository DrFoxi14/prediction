# Deterministic Musical Prediction Engine
## Architecture Proposal — v0.3

**Status:** Architecture and public data contracts revised before any .cpp implementation.  
**Language target:** C++17, STL only.  
**Scope:** Standalone deterministic, monophonic prediction core for later integration with the IDSR semantic graph.  
**Model boundary:** One melodic voice is predicted in v1. Optional harmonic hints provide chord/bass evidence from other IDSR voices without making the predictor polyphonic.

---

## 1. Fundamental constraints

The engine is a deterministic, rule-based scorer. No neural networks, Python, PyTorch, ONNX, black-box ML, or external heavy dependencies are permitted.

The three explainable scoring layers are:

1. **Micro / inertia:** local melodic motion, leap compensation, repetition control, rhythmic continuity, and rests.
2. **Phrase / gravity:** competing tonal hypotheses, exponential evidence forgetting, meter-aware stability attraction, and resolution.
3. **Context / memory:** exact motifs, chromatic transposition, diatonic sequences projected under active tonal hypotheses, melodic contour, and rhythmic patterns.

All behavior-defining coefficients and limits live in parameter structures. No magic constants are hidden in implementation files.

The engine returns ranked hypotheses, not certainty about an unknowable continuation. A prefix of two or three notes is insufficient to identify a unique continuation in general. Competing hypotheses and uncertainty must remain visible.

## 2. v1 data-model decisions

### 2.1 Monophonic stream and optional harmonic evidence

The predictor generates one melodic event at a time. MusicalContext may optionally carry the currently relevant chord tones and/or bass pitch through HarmonicHint.

HarmonicHint is evidence, not a hard candidate filter. Without it, the predictor remains fully functional. This creates a future integration point for IDSR's multi-voice semantic graph without turning v1 into a polyphonic predictor.

### 2.2 Pitch spelling

Pitch stores both sounding MIDI pitch and written spelling. Letter order is C, D, E, F, G, A, B. The enum ordinal is not a chromatic pitch-class value; natural semitone offsets come from an explicit lookup table.

Use scientific pitch notation consistently: C4 = MIDI 60. Enharmonic spellings must remain distinct even when they share the same sounding pitch.

### 2.3 Exact rhythmic representation

Rational numerator and denominator are signed 64-bit integers. Every valid denominator is positive. Valid stored fractions are reduced to canonical form. Addition, subtraction, comparison, and normalization must be overflow-safe. No unchecked signed overflow is allowed.

MetricPosition.offset and Duration.value are expressed in whole-note units. For a time signature N/D, the measure length is exactly N/D whole notes.

### 2.4 Event and rest model

NoteEvent has an explicit EventType::Note or EventType::Rest. A Note must have a valid Pitch; a Rest must not have a pitch. A Rest is a real timed event and participates in phrase boundaries and rhythmic memory.

An event may not cross a barline. A note that continues over a barline is represented by tied event segments in adjacent measures, with tie flags on the note segments. Rest events cannot carry ties.

### 2.5 Time-signature timeline

MusicalContext does not have one global TimeSignature. It has a timeline of TimeSignatureChange records, each indexed by the measure in which the new meter becomes effective.

A lookup helper returns the signature active for any historical or current measure. Updating the meter from measure m onward must not change the signature returned for earlier measures or invalidate previously stored events.

### 2.6 Tonal state

TonalState is stored directly in MusicalContext and contains:
- competing KeyHypothesis entries and their P(k) probabilities;
- an optional dominant hypothesis, selected with deterministic tie-breaking;
- normalized tonal entropy U;
- optional key_signature_prior;
- an anacrusis flag;
- a pickup_phase_unknown flag.

The dominant hypothesis is available to CandidateGenerator without CandidateGenerator depending on the Layer 2 implementation.

Diatonic motif steps are **not** cached under one key at observe-time. They are projected from the stored event history under each currently active key/mode hypothesis during evaluation.

## 3. Public header contracts

The public headers are intended to remain small and STL-only:

- pitch.hpp — note spelling, sounding pitch, diatonic index, canonical comparators.
- rhythm.hpp — int64 exact fractions, checked arithmetic, meter, metric position, metric accent contract.
- event.hpp — Note/Rest events and validation including barline checks.
- tonality.hpp — KeyHypothesis, KeySignaturePrior, TonalState, probability distribution.
- context.hpp — history, harmonic hint, meter timeline, tonal state, bounded motifs.
- parameters.hpp — all formula weights, coefficients, candidate limits, and search limits.
- prediction.hpp — Forward results and per-layer breakdowns.
- infill.hpp — complete Gap candidate sequences and aggregate layer scores.
- candidate_generator.hpp — finite deterministic candidate-generation contract.
- engine.hpp — state setters, observe, Forward, and Gap API.

All code examples and source files use tabs for indentation. The project targets C++17 and the standard library only.

### 3.1 Rational arithmetic and metric helpers

The unsigned magnitude helper must safely handle INT64_MIN:

\[
\operatorname{umag}(x)=
\begin{cases}
0ULL-\operatorname{uint64}(x), & x<0\\
\operatorname{uint64}(x), & x\geq0
\end{cases}
\]

Rational comparison requires positive denominators. Implement comparison without unchecked cross-product overflow (for example, using a continued-fraction comparison), or expose an explicit checked comparison result. Arithmetic helpers must report overflow rather than wrap.

rhythm.hpp declares:
- checked rational construction, addition, subtraction, and comparison;
- infer_pulse_grouping(TimeSignature, output grouping);
- metric_accent(MetricPosition, TimeSignature).

metric_accent returns a normalized value in [0,1], based on the configured/inferred pulse grouping and the position within that measure. If grouping cannot be inferred, it must return an explicit failure/unknown result or a documented neutral fallback; it must not silently invent a meter hierarchy.

### 3.2 Event validity and barline condition

For an event at metric offset o with duration d in a measure of length L=N/D:

\[
o+d\leq L
\]

The addition and comparison are exact and overflow-checked. An event violating this condition is invalid even if a tie flag is set; ties describe adjacent event segments, not an event that spills into the next measure.

### 3.3 Measure timeline API

TimeSignatureChange stores effective_measure_index and TimeSignature. TimeSignatureTimeline stores changes in ascending measure order, has a deterministic lookup for a requested measure, and supports inserting/replacing a change at an effective measure.

MusicalContext exposes a helper such as time_signature_for(measure_index). Existing events are always validated against the timeline entry active at their own measure index.

## 4. Deterministic candidate generation and enharmonic spelling

### 4.1 Finite candidate set

At every Forward step, construct a finite deduplicated list of (pitch, duration) candidates before scoring.

Pitch sources:
1. all sounding pitches within the configured ambitus window below/above the latest sounding note, clipped to configured MIDI bounds;
2. continuations suggested by stored motif matches;
3. optional chord-tone/bass suggestions from harmonic_hint;
4. scale-degree pitches from the current TonalState hypotheses, including permitted chromatic candidates;
5. no pitch for Rest candidates.

Duration sources are the finite configured duration_vocabulary. If rests are enabled, generate rest candidates for each permitted duration.

Deduplicate on event type, sounding pitch (if any), and exact canonical duration. Apply meter, tie, barline, ambitus, and candidate-count constraints before scoring. Stable candidate sorting uses event type, MIDI pitch, rational duration, then canonical spelling order. The exact stable key is part of the public determinism contract.

### 4.2 Deterministic spelling order

Candidate generation works in sounding MIDI values first. Each sounding pitch then receives one deterministic SpelledPitch using TonalState.dominant_hypothesis.

Apply spelling evidence in this order:

1. **Diatonic spelling under the dominant key/mode.** Use the scale-degree letter and the accidental required to reproduce the sounding MIDI pitch.
2. **Functional chromatic alterations.** Before applying a generic melodic-direction heuristic, inspect tonal and harmonic function. For example, in A minor, G-sharp acting as a leading tone resolving to A must be spelled G-sharp, not A-flat. Relevant configured inflections, secondary leading tones, chord spellings, and harmonic-hint evidence take precedence.
3. **Generic melodic direction.** Only if functional evidence is inconclusive, prefer a raised spelling of the preceding scale degree for an ascending chromatic approach, or a lowered spelling of the following scale degree for a descending approach.
4. **Key-signature economy.** If the preceding rules remain tied, prefer the spelling requiring the least alteration under the dominant key signature.
5. **Canonical final tie-break.** Compare diatonic index, letter order C-D-E-F-G-A-B, then accidental order double-flat through double-sharp.

Always verify that the chosen spelling converts back to the original sounding MIDI pitch. Enharmonic spelling does not alter the sounding-pitch score.

## 5. Mathematical scoring

Let candidate x contain event type, pitch p when it is a note, duration r, and metric position m. Layer scores are normalized to [0,1]. The combined Forward score is:

\[
S(x)=w_1M(x)+w_2G(x)+w_3C(x)
\]

where w_1, w_2, and w_3 are externally configured nonnegative layer weights with a positive sum.

### 5.1 Layer 1 — Micro / inertia

Let:
- p_t be the latest sounding pitch in semitone units;
- d_t = p_t - p_(t-1) be the preceding melodic interval;
- Δ = p - p_t be the candidate movement;
- r_t be the previous relevant note duration;
- r be the candidate duration.

#### Directional inertia

\[
I(p)=
\begin{cases}
0.5, & d_t=0\\
0.5, & \Delta=0\\
1, & \operatorname{sign}(\Delta)=\operatorname{sign}(d_t)\\
0, & \text{otherwise}
\end{cases}
\]

When d_t=0, I is 0.5 for every pitch candidate. A repeated note must not receive an inertia advantage merely because the previous interval was also zero.

#### Repetition-aware step preference

\[
T(p)=
\begin{cases}
r_{rep}, & p=p_t\\
e^{-\alpha(|p-p_t|-1)}, & |p-p_t|\geq1
\end{cases}
\]

r_rep is a configurable repetition score (initial example: 0.45). Thus a repeated pitch is not assigned the maximum step score of 1.0. For a one-semitone move, T is 1.0; longer movements decay with alpha.

#### Leap activation with inclusive threshold

For configurable leap threshold J >= 1:

\[
H(d_t)=
\begin{cases}
0, & |d_t|<J\\
1-e^{-\beta(|d_t|-J+1)}, & |d_t|\geq J
\end{cases}
\]

At exactly |d_t|=J, H is positive. The threshold is inclusive and does not accidentally become J+1.

#### Gradual opposite-direction return

Let S(p_t,d_t,k) contain the one- or two-semitone sounding offsets corresponding to an adjacent diatonic scale degree in the opposite direction from the preceding leap under active tonal hypothesis k. The set is built from the active hypotheses and their P(k) values. If tonal evidence is insufficient, use the configured one- and two-semitone fallback offsets in the opposite direction.

Define:

\[
V(p)=
\begin{cases}
0, & p=p_t\\
0, & \operatorname{sign}(\Delta)=\operatorname{sign}(d_t)\\
\max_{s\in\mathcal S}e^{-\gamma||\Delta|-s|}, & \text{otherwise}
\end{cases}
\]

where S is the union of permitted gradual return step sizes for the active tonal hypotheses. This favors an opposite-direction step of one or two semitones rather than requiring exactly one chromatic semitone.

#### Combined directional term

There is no separately added leap-recovery term and no fixed 0.70 ceiling on continuation. Directional inertia and leap compensation use disjoint support:

\[
M_{dir}(p)=
(1-\rho_I H(d_t))I(p)+H(d_t)V(p)
\]

where rho_I is configurable in [0,1]. On same-direction movement V is zero; on a gradual opposite-direction return I is zero; on repetition V and leap compensation are zero. With no active leap H=0, ordinary continuation is not artificially capped by a redundant inertia/leap blend.

#### Rhythmic continuity and pulse-group completion

The base duration-ratio similarity is:

\[
R_{ratio}(r,r_t)=e^{-\delta|\log_2(r/r_t)|}
\]

A dotted rhythmic value may be followed by a shorter value that completes the current pulse group. For example, in 4/4 grouped as 2+2 quarter-note units, a dotted quarter (3/8 whole-note units) followed by an eighth (1/8) completes the first half-note pulse group.

Let d_g(m) be the exact remaining duration from candidate onset m to the end of its current pulse group, and L_g(m) the length of that group. Define:

\[
C_{group}(r,m)=
\begin{cases}
e^{-\kappa|r-d_g(m)|/L_g(m)}, & \text{if the group is known}\\
0.5, & \text{if grouping is unknown}
\end{cases}
\]

Then:

\[
R(r,m)=(1-\omega_g)R_{ratio}(r,r_t)+\omega_g C_{group}(r,m)
\]

where omega_g is the configurable pulse-group-completion weight. Durations and group boundaries are computed as exact rationals; floating point is used only after exact validity checks.

#### Note score

\[
M_{note}(x)=
a_{dir}M_{dir}(p)+a_TT(p)+a_RR(r,m)
\]

with nonnegative a_dir, a_T, and a_R summing to one. The parameters map one-to-one to directional_weight, step_weight, and rhythmic_weight.

#### Explicit Rest score

Rest candidates do not have a pitch and never receive pitch-direction, step, or tonal pitch scores.

Define the phrase/rest propensity:

\[
P_{rest}(m)=\operatorname{clamp}
\left(
r_0+r_w(1-A(m))+r_bB(m)+r_pQ_{rest},0,1
\right)
\]

where:
- A(m) is normalized metric accent;
- B(m) is phrase-boundary strength in [0,1] from the deterministic phrase-state tracker;
- Q_rest is the bounded recent rest-pattern match score;
- r_0, r_w, r_b, and r_p are configurable parameters.

Then:

\[
M_{rest}(r,m)=
a_{rr}R(r,m)+a_{rp}P_{rest}(m)
\]

with a_rr and a_rp nonnegative and summing to one. The exact Rest weights and propensity coefficients live in MicroParameters. This makes Rest scoring explicit, bounded, and independently inspectable.

### 5.2 Layer 2 — Phrase and tonal gravity

Maintain competing key/mode hypotheses k. A single key must not be fixed prematurely.

For observed note i, define evidence mass q_i proportional to its exact notated duration and metric accent:

\[
q_i=r_i(1+\xi A(m_i))
\]

Rests contribute no pitch evidence. The factor xi is configurable. Let Δt_i be elapsed notated time between the observation and the current analysis point; lambda is the configurable forgetting rate.

Let W_prior be positive prior mass, and K_prior(k) the prior evidence for hypothesis k. The normalized evidence is:

\[
\bar K(k)=
\frac{
K_{prior}(k)+
\sum_{i=1}^{N}q_i e^{-\lambda\Delta t_i}h_k(p_i)
}{
W_{prior}+\sum_{i=1}^{N}q_i e^{-\lambda\Delta t_i}
}
+\eta_hH_k(\text{harmonic\_hint})
\]

The optional key_signature_prior contributes to K_prior and W_prior according to its configured strength. The optional harmonic hint contributes only through H_k and eta_h. If no harmonic hint is supplied, this term is zero.

The duration-based q_i prevents many short sixteenth notes from overwhelming longer notes solely because they are more numerous. Dividing by the total decayed mass prevents accumulated evidence from growing without bound and driving softmax toward artificial saturation.

Normalize hypotheses with a stable softmax:

\[
P(k)=\frac{e^{\bar K(k)/\tau}}{\sum_j e^{\bar K(j)/\tau}}
\]

where tau is positive and externally configurable. Compute normalized entropy:

\[
U=
\begin{cases}
0, & |\mathcal K|\leq1\\
-\dfrac{\sum_kP(k)\log P(k)}{\log|\mathcal K|}, & \text{otherwise}
\end{cases}
\]

#### Metric- and duration-dependent stability

Do not force tonic/dominant attraction on every weak beat. Define normalized metric accent A(m) and bounded duration strength D(r), both in [0,1].

\[
\mu(m,r)=\operatorname{clamp}
\left(
\mu_0+\mu_mA(m)+\mu_rD(r),0,1
\right)
\]

Let sigma_k(p) be mode-aware tonal/harmonic stability, and b_k(p) a less directive baseline compatibility such as scale membership.

\[
G_s(p,m,r)=
\sum_kP(k)
\left[
\mu(m,r)\sigma_k(p)+(1-\mu(m,r))b_k(p)
\right]
\]

On weak metric positions and short durations, mu is smaller and the stability pull is softened. Stronger phrase landings and longer notes allow more stability attraction.

#### Resolution

Let TendencyState expose a bounded unresolved_tendency value U_res in [0,1], plus the current tendency target/function. The candidate resolution score is:

\[
G_{res}(x)=\operatorname{clamp}
\left(
\operatorname{resolve}(x,\text{TendencyState},\text{harmonic\_hint}),0,1
\right)
\]

It rewards a candidate only when it resolves a detected tendency (for example a leading tone, suspension, or configured voice-leading expectation). A stable pitch without a relevant active tendency receives no automatic resolution bonus.

Layer 2 has exactly two orthogonal terms:

\[
G(x)=g_sG_s(p,m,r)+g_{res}G_{res}(x)
\]

with g_s and g_res nonnegative and summing to one. There is no separate G_landing term: metric accent and duration already affect mu and therefore G_s. This avoids double-counting.

#### Explicit tension formula

Let:
- S_last = sum_k P(k) sigma_k(p_last), the expected tonal stability of the latest sounding note;
- U_res be the normalized unresolved-tendency state in [0,1];
- d_last be the latest melodic interval;
- J be the configured leap threshold;
- D_max be the configured leap-displacement normalization range, with D_max > 0.

Define:

\[
L_{disp}=
\operatorname{clamp}
\left(
\frac{\max(0,|d_{last}|-J+1)}{D_{max}},0,1
\right)
\]

Then:

\[
\operatorname{tension}=
t_s(1-S_{last})+
t_uU_{res}+
t_lL_{disp}
\]

where t_s, t_u, and t_l are nonnegative configurable coefficients summing to one. Clamp the final value to [0,1]. If no previous sounding note exists, L_disp is zero. Rests do not create a pitch leap; they may preserve or decay U_res according to the phrase-state rules. Tonal entropy U is reported separately as uncertainty and is not automatically equated with musical tension.

### 5.3 Layer 3 — Context and memory

Memory is evaluated against stored history at prediction time. Chromatic intervals and contour may be cached online. Diatonic degree steps are projected from history separately under each active key/mode hypothesis; they are not frozen under one tonal interpretation during observe().

Compare:
- exact pitch/motif recurrence;
- chromatically transposed motif recurrence;
- diatonic/tonal sequence recurrence under each active hypothesis;
- melodic contour;
- exact rhythmic ratios.

A chromatic transposition requires:

\[
p'_i=p_i+\Delta_{semi},\qquad \Delta_{semi}\ne0
\]

A diatonic sequence transposition under active hypothesis k requires:

\[
deg'_i=deg_i+\Delta_{deg},\qquad \Delta_{deg}\ne0
\]

with one consistent degree offset across the matched span. Weight each hypothesis-specific diatonic match by P(k).

To avoid double-rewarding an exact repetition as both an exact match and a transposition, combine the motif-family evidence with max:

\[
E_{motif}=
\max(E_{exact},E_{chromatic\_transposed},E_{diatonic\_transposed})
\]

Contour similarity:

\[
E_{contour}=
\frac{\text{matching contour positions}}{\text{compared positions}}
\]

Rhythmic similarity:

\[
Q(r)=
\max_{m\in\mathcal M_r}
\operatorname{clamp}
\left(
1-\frac{D(r,m)}{D_{max}},0,1
\right)
\]

D is a normalized distance over exact rational duration ratios. D_max is the configured rhythm_distance_max. Empty motif memory is neutral, not a false match.

The complete memory score is:

\[
C(x)=c_mE_{motif}+c_cE_{contour}+c_rQ(r)
\]

where c_m, c_c, and c_r are nonnegative and sum to one. Recency weighting uses a configurable exponential decay. Minimum motif length and specificity checks reduce accidental short matches. Debug output identifies the matched history span and match type.

### 5.4 Combined score and Forward confidence

\[
S_i=w_1M_i+w_2G_i+w_3C_i
\]

Candidate-set confidence:

\[
P_i=
\frac{e^{S_i/\tau_s}}
{\sum_{j=1}^{N}e^{S_j/\tau_s}}
\]

tau_s is EngineParameters.scoring_temperature. This is a softmax-normalized ranking over the generated candidate set, not automatically a calibrated real-world probability. It must be called candidate-set confidence until calibration is tested against held-out musical corpora.

Each Forward candidate exposes raw layer scores and weighted contributions w_1M_i, w_2G_i, and w_3C_i. Optional debug text may be disabled, but numerical explanations are always present.

## 6. Gap / Infill without length bias

Let X=(x_1,...,x_m) be a complete candidate sequence with exact event durations dur(x_i), and let B be the requested exact gap budget:

\[
B=\sum_{i=1}^{m}\operatorname{dur}(x_i)
\]

The duration-weighted sequence score is:

\[
S_{gap}(X)=
\frac{1}{B}\sum_{i=1}^{m}
\operatorname{dur}(x_i)S(x_i)
+\lambda_LJ_L(X,L)
+\lambda_RJ_R(X,R)
\]

This is a weighted mean over the missing duration, not a sum over event count. Splitting one event into multiple shorter events does not automatically increase its score. Boundary weights lambda_L and lambda_R are explicit InfillParameters.

Apply the same duration-weighted average separately to each raw layer:

\[
M_{gap}(X)=\frac{1}{B}\sum_i\operatorname{dur}(x_i)M(x_i)
\]

\[
G_{gap}(X)=\frac{1}{B}\sum_i\operatorname{dur}(x_i)G(x_i)
\]

\[
C_{gap}(X)=\frac{1}{B}\sum_i\operatorname{dur}(x_i)C(x_i)
\]

and to each weighted contribution:

\[
\operatorname{contrib}_{M,gap}
=\frac{1}{B}\sum_i\operatorname{dur}(x_i)w_1M(x_i)
\]

with equivalent expressions for Gravity and Memory. Boundary contributions are reported separately and added to raw_score according to the documented boundary weighting; they must not be falsely attributed to one of the three layers.

All duration sums and the ratio dur(x_i)/B are computed from exact rational values before conversion to floating point for scoring.

Hard constraints:
- exact rational duration sum equals B;
- no event crosses a barline;
- all notes, rests, ties, and metric positions are valid;
- rhythmic vocabulary and configured search limits are respected;
- left and right boundary compatibility are evaluated explicitly.

Gap confidence is a softmax across complete candidate sequences, not across individual notes. If no valid sequence is found, return an explicit empty/unsatisfied result; never relax the budget silently.

Use bounded deterministic beam search or dynamic programming. Candidate order and tie-breaking are stable across runs and platforms for identical inputs and parameters.

## 7. Parameter-to-formula contract

The parameter structures must map one-to-one to the formulas:

- MicroParameters: directional_weight, step_weight, rhythmic_weight; repetition_step_score; step decay; leap threshold and growth; gradual-return decay; inertia attenuation rho_I; rhythmic ratio decay; pulse-group completion weight/decay; Rest timing/propensity weights and Rest propensity coefficients.
- GravityParameters: stability_weight and resolution_weight (no orphan tonal_center_weight); tonal forgetting lambda; evidence accent factor xi; prior mass; tonal temperature; harmonic-hint weight; metric/duration stability coefficients; tension component weights and leap normalization range.
- MemoryParameters: motif, contour, and rhythm weights; rhythm_distance_max; recency decay; motif length and retention bounds.
- CandidateGeneratorParameters: MIDI bounds, ambitus window, non-empty exact duration vocabulary, Rest inclusion, harmonic candidate inclusion, and finite candidate caps.
- InfillParameters: left_boundary_weight (lambda_L), right_boundary_weight (lambda_R), beam width, maximum missing events, and per-step candidate cap.
- EngineParameters: layer weights, scoring_temperature (tau_s), all sub-parameters, Top-K, and optional textual debug explanations.

Parameter validation must reject non-finite values, invalid ranges, invalid weight sums, empty/invalid duration vocabularies, and zero search limits before prediction begins.

## 8. Performance and determinism

The Forward target below 1 ms per step is a benchmark goal, not a hardware-independent guarantee. Measure p50, p95, and p99 with compiler flags, hardware, context length, and candidate counts recorded.

For v1, keep STL code clean and avoid unnecessary allocations. Reserve vector capacity where sizes are known, keep history/motif limits bounded, and reuse working buffers where measurement justifies it. Verbose explanation strings are optional through a debug flag. Do not promise zero dynamic allocations while public contexts/results use vector, deque, optional, and nested containers. Strict zero-allocation behavior is a later profiling-driven optimization after predictive accuracy is validated.

## 9. Required tests before any .cpp predictor implementation

Contract tests must cover:
- INT64_MIN in unsigned_magnitude without undefined behavior;
- exact rational comparison and checked-overflow reporting;
- MIDI range rejection, including octave values that derive MIDI below 0 or above 127;
- enharmonic octave boundaries: B-sharp 3 = C4 and C-flat 4 = B3 in sounding pitch;
- event rejection when offset plus duration exceeds the active measure length;
- tie-segment events that end exactly at the barline;
- historical event validity after a meter change (for example 4/4 in measure 0, 6/8 from measure 1);
- meter grouping lookup and metric-accent contract;
- TonalState distribution, dominant hypothesis, prior, entropy, and pickup flags;
- EngineParameters defaults: all weights valid, all numeric parameters finite/in-range, and non-empty valid duration vocabulary;
- distinct Forward PredictionResult and GapPredictionResult return types;
- duration-weighted Gap aggregation invariance when one event is split into equivalent shorter events.

No predictor implementation (.cpp) is part of this phase.

## 10. Repository state after v0.3

The v0.3 delivery updates ARCHITECTURE.md, tonality.hpp, the existing public headers, and tests/test_contracts.cpp only. It must not add implementation .cpp files. The next step is local compilation and review on the target Mac with strict warnings, before implementation begins.
