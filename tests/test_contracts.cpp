#include <cassert>
#include <cstdint>
#include <type_traits>
#include <utility>
#include <vector>

#include "prediction/candidate_generator.hpp"
#include "prediction/engine.hpp"
#include "prediction/event.hpp"
#include "prediction/infill.hpp"
#include "prediction/pitch.hpp"
#include "prediction/rhythm.hpp"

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
	const SpelledPitch c4_spelling{
		Letter::C,
		Accidental::Natural,
		4
	};
	const Pitch c4{c4_spelling, 60, 0};

	assert(is_valid_pitch(c4));
	assert(midi_from_spelling(c4_spelling) == 60);
	assert(pitch_class_from_spelling(c4_spelling) == 0);

	const SpelledPitch db4_spelling{
		Letter::D,
		Accidental::Flat,
		4
	};
	const Pitch db4{db4_spelling, 61, 1};

	assert(is_valid_pitch(db4));
	assert(midi_from_spelling(db4_spelling) == 61);

	const Rational quarter{1, 4};
	const Rational two_eighths{2, 8};
	assert(is_canonical_rational(quarter));
	assert(!is_canonical_rational(two_eighths));
	assert(rational_equal(quarter, two_eighths));

	const TimeSignature six_eight{6, 8, {3, 3}};
	assert(is_valid_time_signature(six_eight));

	const MetricPosition valid_position{{5, 8}, 0};
	assert(is_valid_metric_position(valid_position, six_eight));

	const MetricPosition invalid_position{{6, 8}, 0};
	assert(!is_valid_metric_position(invalid_position, six_eight));

	NoteEvent note;
	note.type = EventType::Note;
	note.pitch = c4;
	note.duration = Duration{{1, 4}};
	note.position = MetricPosition{{0, 1}, 0};
	note.velocity = 90;

	assert(is_valid_event(note, TimeSignature{4, 4, {2, 2}}));

	NoteEvent rest;
	rest.type = EventType::Rest;
	rest.pitch = std::nullopt;
	rest.duration = Duration{{1, 8}};
	rest.position = MetricPosition{{1, 4}, 0};

	assert(is_valid_event(rest, TimeSignature{4, 4, {2, 2}}));

	rest.pitch = c4;
	assert(!is_valid_event(rest, TimeSignature{4, 4, {2, 2}}));

	HarmonicHint hint;
	hint.chord_tones = {c4, db4};
	hint.bass = c4;
	hint.strength = 0.8;

	assert(is_valid_harmonic_hint(hint));

	GapCandidatePrediction gap_candidate;
	gap_candidate.events = {note, rest};
	gap_candidate.total_duration = Duration{{3, 8}};
	assert(gap_candidate.events.size() == 2);

	GapPredictionResult gap_result;
	gap_result.candidates.push_back(gap_candidate);
	assert(gap_result.candidates.front().events.size() == 2);

	return 0;
}
