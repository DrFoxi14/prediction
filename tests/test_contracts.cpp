#include <cassert>
#include <cstdint>
#include <limits>
#include <type_traits>
#include <utility>
#include <vector>

#include "prediction/candidate_generator.hpp"
#include "prediction/context.hpp"
#include "prediction/engine.hpp"
#include "prediction/event.hpp"
#include "prediction/infill.hpp"
#include "prediction/parameters.hpp"
#include "prediction/pitch.hpp"
#include "prediction/rhythm.hpp"
#include "prediction/tonality.hpp"

using namespace prediction;

static_assert(static_cast<unsigned>(Letter::C) == 0);
static_assert(static_cast<unsigned>(Letter::D) == 1);
static_assert(static_cast<unsigned>(Letter::B) == 6);

static_assert(std::is_same_v<
	decltype(std::declval<const PredictionEngine&>().predict_gap(
		std::declval<const std::vector<NoteEvent>&>(),
		std::declval<const std::vector<NoteEvent>&>(),
		std::declval<Duration>(),
		std::declval<MetricPosition>()
	)),
	GapPredictionResult
>);

int main() {
	const std::int64_t minimum =
		std::numeric_limits<std::int64_t>::min();

	assert(unsigned_magnitude(minimum) ==
		(std::uint64_t{1} << 63U));

	Rational overflow_result;
	assert(!checked_add(
		Rational{std::numeric_limits<std::int64_t>::max(), 1},
		Rational{1, 1},
		overflow_result
	));

	const Rational quarter{1, 4};
	const Rational two_eighths{2, 8};
	assert(is_canonical_rational(quarter));
	assert(!is_canonical_rational(two_eighths));
	assert(rational_equal(quarter, two_eighths));
	assert(rational_less(Rational{1, 8}, quarter));
	assert(!rational_less(Rational{1, 4}, quarter));
	assert(!rational_less(Rational{1, 4}, Rational{1, -4}));

	const SpelledPitch c4_spelling{
		Letter::C,
		Accidental::Natural,
		4
	};
	const Pitch c4{c4_spelling, 60, 0};

	assert(is_valid_pitch(c4));
	assert(midi_from_spelling(c4_spelling) == 60);
	assert(pitch_class_from_spelling(c4_spelling) == 0);
	assert(diatonic_index(c4_spelling) == 28);

	const SpelledPitch db4_spelling{
		Letter::D,
		Accidental::Flat,
		4
	};
	const Pitch db4{db4_spelling, 61, 1};
	assert(is_valid_pitch(db4));

	const SpelledPitch bsharp3_spelling{
		Letter::B,
		Accidental::Sharp,
		3
	};
	const Pitch bsharp3{bsharp3_spelling, 60, 0};
	assert(is_valid_pitch(bsharp3));
	assert(same_sounding_pitch(bsharp3, c4));

	const SpelledPitch cb4_spelling{
		Letter::C,
		Accidental::Flat,
		4
	};
	const Pitch cb4{cb4_spelling, 59, 11};

	const SpelledPitch b3_spelling{
		Letter::B,
		Accidental::Natural,
		3
	};
	const Pitch b3{b3_spelling, 59, 11};

	assert(is_valid_pitch(cb4));
	assert(is_valid_pitch(b3));
	assert(same_sounding_pitch(cb4, b3));

	const SpelledPitch invalid_low_spelling{
		Letter::C,
		Accidental::Natural,
		-50
	};
	const Pitch invalid_low{invalid_low_spelling, -588, 0};
	assert(!is_valid_pitch(invalid_low));

	const SpelledPitch invalid_high_spelling{
		Letter::C,
		Accidental::Natural,
		10
	};
	const Pitch invalid_high{invalid_high_spelling, 132, 0};
	assert(!is_valid_pitch(invalid_high));

	assert(SpelledPitchLess{}(bsharp3_spelling, c4_spelling));
	assert(PitchLess{}(bsharp3, db4));

	const TimeSignature four_four{4, 4, {2, 2}};
	const TimeSignature six_eight{6, 8, {3, 3}};
	const TimeSignature inferred_grouping{5, 8, {}};
	assert(is_valid_time_signature(four_four));
	assert(is_valid_time_signature(six_eight));
	assert(is_valid_time_signature(inferred_grouping));

	const MetricPosition valid_six_eight_position{{5, 8}, 0};
	assert(is_valid_metric_position(
		valid_six_eight_position,
		six_eight
	));

	const MetricPosition invalid_six_eight_position{{6, 8}, 0};
	assert(!is_valid_metric_position(
		invalid_six_eight_position,
		six_eight
	));

	NoteEvent note;
	note.type = EventType::Note;
	note.pitch = c4;
	note.duration = Duration{{1, 4}};
	note.position = MetricPosition{{0, 1}, 0};
	note.velocity = 90;

	assert(is_valid_event(note, four_four));

	NoteEvent rest;
	rest.type = EventType::Rest;
	rest.pitch = std::nullopt;
	rest.duration = Duration{{1, 8}};
	rest.position = MetricPosition{{1, 4}, 0};

	assert(is_valid_event(rest, four_four));

	rest.pitch = c4;
	assert(!is_valid_event(rest, four_four));

	NoteEvent crossing_barline = note;
	crossing_barline.position = MetricPosition{{3, 4}, 0};
	crossing_barline.duration = Duration{{1, 2}};
	assert(!is_valid_event(crossing_barline, four_four));

	NoteEvent tied_at_barline = note;
	tied_at_barline.position = MetricPosition{{3, 4}, 0};
	tied_at_barline.duration = Duration{{1, 4}};
	tied_at_barline.tied_to_next = true;
	assert(is_valid_event(tied_at_barline, four_four));

	NoteEvent historical_event = tied_at_barline;
	historical_event.tied_to_next = false;
	MusicalContext context;
	context.history.push_back(historical_event);

	const TimeSignature* original_meter =
		context.time_signature_for(0);
	assert(original_meter != nullptr);
	assert(original_meter->numerator == 4);
	assert(original_meter->denominator == 4);
	assert(is_valid_event(
		context.history.front(),
		*original_meter
	));

	assert(context.meter_timeline.set_change(1, six_eight));

	const TimeSignature* historical_meter =
		context.time_signature_for(0);
	const TimeSignature* current_meter =
		context.time_signature_for(1);

	assert(historical_meter != nullptr);
	assert(current_meter != nullptr);
	assert(historical_meter->numerator == 4);
	assert(historical_meter->denominator == 4);
	assert(current_meter->numerator == 6);
	assert(current_meter->denominator == 8);
	assert(is_valid_event(
		context.history.front(),
		*historical_meter
	));

	NoteEvent event_in_new_meter = note;
	event_in_new_meter.position = MetricPosition{{5, 8}, 1};
	event_in_new_meter.duration = Duration{{1, 8}};
	assert(is_valid_event(event_in_new_meter, *current_meter));

	const KeyHypothesis c_ionian{
		Letter::C,
		Accidental::Natural,
		Mode::Ionian
	};
	const KeyHypothesis a_aeolian{
		Letter::A,
		Accidental::Natural,
		Mode::Aeolian
	};

	TonalState tonal_state;
	tonal_state.distribution = {
		{c_ionian, 0.60, 0.70},
		{a_aeolian, 0.40, 0.50}
	};
	tonal_state.dominant_hypothesis = c_ionian;
	tonal_state.entropy = 0.97;
	tonal_state.key_signature_prior =
		KeySignaturePrior{0, Mode::Ionian, 0.75};
	tonal_state.anacrusis = true;
	tonal_state.pickup_phase_unknown = true;

	assert(is_valid_tonal_state(tonal_state));
	assert(KeyHypothesisLess{}(c_ionian, a_aeolian));
	context.tonal_state = tonal_state;
	assert(context.tonal_state.dominant_hypothesis.has_value());

	HarmonicHint hint;
	hint.chord_tones = {c4, db4};
	hint.bass = c4;
	hint.strength = 0.8;

	assert(is_valid_harmonic_hint(hint));
	context.harmonic_hint = hint;

	const EngineParameters defaults;
	assert(!defaults.candidates.duration_vocabulary.empty());
	assert(is_valid_engine_parameters(defaults));

	EngineParameters invalid_defaults;
	invalid_defaults.candidates.duration_vocabulary.clear();
	assert(!is_valid_engine_parameters(invalid_defaults));

	GapCandidatePrediction gap_candidate;
	gap_candidate.events = {note, rest};
	gap_candidate.total_duration = Duration{{3, 8}};
	assert(gap_candidate.events.size() == 2);

	GapPredictionResult gap_result;
	gap_result.candidates.push_back(gap_candidate);
	assert(gap_result.candidates.front().events.size() == 2);

	return 0;
}
