#include "prediction/candidate_generator.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace prediction {

namespace {

bool valid_generator_parameters(
	const CandidateGeneratorParameters& parameters
) noexcept {
	if (parameters.midi_min < 0 ||
		parameters.midi_max > 127 ||
		parameters.midi_min > parameters.midi_max ||
		parameters.fallback_pitch < parameters.midi_min ||
		parameters.fallback_pitch > parameters.midi_max ||
		!std::isfinite(parameters.rest_candidate_fraction) ||
		parameters.rest_candidate_fraction < 0.0 ||
		parameters.rest_candidate_fraction > 1.0 ||
		parameters.pitch_window_below > 127U ||
		parameters.pitch_window_above > 127U ||
		static_cast<unsigned int>(parameters.default_note_velocity) >
			127U ||
		parameters.duration_vocabulary.empty() ||
		parameters.max_pitch_candidates == 0U ||
		parameters.max_event_candidates == 0U ||
		(parameters.include_rests &&
			parameters.max_event_candidates < 2U)) {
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
	for (const MusicalEvent& event : context.history) {
		if (!is_valid_event(event)) {
			return result;
		}
	}
	if (context.harmonic_hint.has_value() &&
		!is_valid_harmonic_hint(*context.harmonic_hint)) {
		return result;
	}

	std::vector<std::int16_t> pitches;
	std::vector<std::int16_t> preferred_pitches;
	std::int16_t center = parameters_.fallback_pitch;
	for (auto iterator = context.history.rbegin();
		iterator != context.history.rend();
		++iterator) {
		if (iterator->type == EventType::Note &&
			iterator->midi_pitch.has_value()) {
			center = *iterator->midi_pitch;
			break;
		}
	}

	center = std::clamp(
		center,
		parameters_.midi_min,
		parameters_.midi_max
	);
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
	const std::int16_t lower =
		static_cast<std::int16_t>(bounded_lower);
	const std::int16_t upper =
		static_cast<std::int16_t>(bounded_upper);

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
				pitch <= parameters_.midi_max) {
				if (!contains_pitch(pitches, pitch)) {
					pitches.push_back(pitch);
				}
				if (!contains_pitch(preferred_pitches, pitch)) {
					preferred_pitches.push_back(pitch);
				}
			}
		}
		if (context.harmonic_hint->bass_midi_pitch.has_value()) {
			const std::int16_t bass =
				*context.harmonic_hint->bass_midi_pitch;
			if (bass >= parameters_.midi_min &&
				bass <= parameters_.midi_max) {
				if (!contains_pitch(pitches, bass)) {
					pitches.push_back(bass);
				}
				if (!contains_pitch(preferred_pitches, bass)) {
					preferred_pitches.push_back(bass);
				}
			}
		}
	}

	std::sort(pitches.begin(), pitches.end());
	std::sort(
		preferred_pitches.begin(),
		preferred_pitches.end()
	);

	std::vector<std::int16_t> ordered_pitches;
	ordered_pitches.reserve(std::min(
		pitches.size(),
		static_cast<std::size_t>(
			parameters_.max_pitch_candidates
		)
	));
	if (contains_pitch(pitches, center)) {
		ordered_pitches.push_back(center);
	}
	for (const std::int16_t pitch : preferred_pitches) {
		if (ordered_pitches.size() >=
			static_cast<std::size_t>(
				parameters_.max_pitch_candidates
			)) {
			break;
		}
		if (contains_pitch(pitches, pitch) &&
			!contains_pitch(ordered_pitches, pitch)) {
			ordered_pitches.push_back(pitch);
		}
	}

	std::vector<std::int16_t> remaining;
	remaining.reserve(pitches.size());
	for (const std::int16_t pitch : pitches) {
		if (!contains_pitch(ordered_pitches, pitch)) {
			remaining.push_back(pitch);
		}
	}
	std::stable_sort(
		remaining.begin(),
		remaining.end(),
		[center](std::int16_t left, std::int16_t right) {
			const int left_distance = std::abs(
				static_cast<int>(left) -
				static_cast<int>(center)
			);
			const int right_distance = std::abs(
				static_cast<int>(right) -
				static_cast<int>(center)
			);
			return left_distance == right_distance
				? left < right
				: left_distance < right_distance;
		}
	);
	for (const std::int16_t pitch : remaining) {
		if (ordered_pitches.size() >=
			static_cast<std::size_t>(
				parameters_.max_pitch_candidates
			)) {
			break;
		}
		ordered_pitches.push_back(pitch);
	}
	pitches = std::move(ordered_pitches);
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
	const std::size_t requested_rest_slots =
		static_cast<std::size_t>(std::ceil(
			static_cast<double>(maximum_events) *
			parameters_.rest_candidate_fraction
		));
	const std::size_t rest_capacity =
		maximum_events > 1U ? maximum_events - 1U : 0U;
	const std::size_t rest_slots =
		parameters_.include_rests
			? std::min(
				rest_capacity,
				std::min(
					durations.size(),
					std::max<std::size_t>(1U, requested_rest_slots)
				)
			)
			: 0U;
	const std::size_t note_limit = maximum_events - rest_slots;
	result.candidates.reserve(maximum_events);

	for (const Rational& duration : durations) {
		for (const std::int16_t pitch : pitches) {
			if (result.candidates.size() >= note_limit) {
				result.diagnostics.candidate_limit_reached = true;
				break;
			}
			MusicalEvent event;
			event.type = EventType::Note;
			event.midi_pitch = pitch;
			event.onset = next_onset;
			event.duration = duration;
			event.velocity = parameters_.default_note_velocity;
			if (is_valid_event(event)) {
				result.candidates.push_back(event);
			}
		}
		if (result.candidates.size() >= note_limit) {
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
			if (is_valid_event(event)) {
				result.candidates.push_back(event);
			}
		}
	}

	result.diagnostics.event_candidates =
		static_cast<unsigned>(result.candidates.size());
	return result;
}

} // namespace prediction
