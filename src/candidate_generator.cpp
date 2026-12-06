#include "prediction/candidate_generator.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <tuple>

namespace prediction {

namespace {

bool valid_generator_parameters(
	const CandidateGeneratorParameters& parameters
) noexcept {
	if (parameters.midi_min < 0 ||
		parameters.midi_max > 127 ||
		parameters.midi_min > parameters.midi_max ||
		parameters.duration_vocabulary.empty() ||
		parameters.max_pitch_candidates == 0U ||
		parameters.max_event_candidates == 0U) {
		return false;
	}

	for (std::size_t index = 0;
		index < parameters.duration_vocabulary.size();
		++index) {
		if (!is_positive_rational(
			parameters.duration_vocabulary[index]
		)) {
			return false;
		}
		for (std::size_t other = index + 1;
			other < parameters.duration_vocabulary.size();
			++other) {
			if (rational_equal(
				parameters.duration_vocabulary[index],
				parameters.duration_vocabulary[other]
			)) {
				return false;
			}
		}
	}
	return true;
}

bool contains_pitch(
	const std::vector<std::int16_t>& pitches,
	std::int16_t pitch
) {
	return std::find(pitches.begin(), pitches.end(), pitch) !=
		pitches.end();
}

} // namespace

CandidateGenerator::CandidateGenerator(
	const CandidateGeneratorParameters& parameters
) : parameters_(parameters) {
	if (!valid_generator_parameters(parameters_)) {
		throw std::invalid_argument(
			"Invalid candidate generator parameters"
		);
	}
}

CandidateGenerationResult CandidateGenerator::generate_next(
	const MusicalContext& context,
	const Rational& next_onset
) const {
	CandidateGenerationResult result;
	if (!is_canonical_rational(next_onset) || next_onset.num < 0) {
		return result;
	}

	std::vector<std::int16_t> pitches;
	std::int16_t center = 60;
	bool has_center = false;
	for (auto iterator = context.history.rbegin();
		iterator != context.history.rend();
		++iterator) {
		if (iterator->type == EventType::Note &&
			iterator->midi_pitch.has_value()) {
			center = *iterator->midi_pitch;
			has_center = true;
			break;
		}
	}

	std::int16_t lower = parameters_.midi_min;
	std::int16_t upper = parameters_.midi_max;
	if (has_center) {
		const int bounded_lower = std::max(
			static_cast<int>(parameters_.midi_min),
			static_cast<int>(center) -
				static_cast<int>(parameters_.pitch_window_below)
		);
		const int bounded_upper = std::min(
			static_cast<int>(parameters_.midi_max),
			static_cast<int>(center) +
				static_cast<int>(parameters_.pitch_window_above)
		);
		lower = static_cast<std::int16_t>(bounded_lower);
		upper = static_cast<std::int16_t>(bounded_upper);
	}

	for (int pitch = static_cast<int>(lower);
		pitch <= static_cast<int>(upper);
		++pitch) {
		pitches.push_back(static_cast<std::int16_t>(pitch));
	}

	if (parameters_.include_harmonic_tones &&
		context.harmonic_hint.has_value()) {
		for (const std::int16_t pitch :
			context.harmonic_hint->chord_tones) {
			if (pitch >= parameters_.midi_min &&
				pitch <= parameters_.midi_max &&
				!contains_pitch(pitches, pitch)) {
				pitches.push_back(pitch);
			}
		}
		if (context.harmonic_hint->bass_midi_pitch.has_value()) {
			const std::int16_t bass =
				*context.harmonic_hint->bass_midi_pitch;
			if (bass >= parameters_.midi_min &&
				bass <= parameters_.midi_max &&
				!contains_pitch(pitches, bass)) {
				pitches.push_back(bass);
			}
		}
	}

	std::sort(pitches.begin(), pitches.end());
	if (pitches.size() > parameters_.max_pitch_candidates) {
		std::vector<std::int16_t> selected;
		selected.reserve(parameters_.max_pitch_candidates);
		if (has_center && contains_pitch(pitches, center)) {
			selected.push_back(center);
		}
		for (const std::int16_t pitch : pitches) {
			if (selected.size() >= parameters_.max_pitch_candidates) {
				break;
			}
			if (!contains_pitch(selected, pitch)) {
				selected.push_back(pitch);
			}
		}
		std::sort(selected.begin(), selected.end());
		pitches = std::move(selected);
	}
	result.diagnostics.pitch_candidates =
		static_cast<unsigned>(pitches.size());

	std::vector<Rational> durations = parameters_.duration_vocabulary;
	std::sort(
		durations.begin(),
		durations.end(),
		[](const Rational& left, const Rational& right) {
			return rational_less(left, right);
		}
	);

	const std::size_t maximum_events =
		static_cast<std::size_t>(parameters_.max_event_candidates);
	const std::size_t estimated_events =
		pitches.size() * durations.size() +
		(parameters_.include_rests ? durations.size() : 0U);
	result.candidates.reserve(std::min(
		maximum_events,
		estimated_events
	));

	for (const std::int16_t pitch : pitches) {
		for (const Rational& duration : durations) {
			if (result.candidates.size() >= maximum_events) {
				result.diagnostics.candidate_limit_reached = true;
				break;
			}
			MusicalEvent event;
			event.type = EventType::Note;
			event.midi_pitch = pitch;
			event.onset = next_onset;
			event.duration = duration;
			event.velocity = 80;
			result.candidates.push_back(event);
		}
		if (result.candidates.size() >= maximum_events) {
			break;
		}
	}

	if (parameters_.include_rests) {
		for (const Rational& duration : durations) {
			if (result.candidates.size() >= maximum_events) {
				result.diagnostics.candidate_limit_reached = true;
				break;
			}
			MusicalEvent event;
			event.type = EventType::Rest;
			event.midi_pitch.reset();
			event.onset = next_onset;
			event.duration = duration;
			event.velocity = 0;
			result.candidates.push_back(event);
		}
	}

	result.diagnostics.event_candidates =
		static_cast<unsigned>(result.candidates.size());
	return result;
}

} // namespace prediction
