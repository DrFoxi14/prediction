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

inline bool is_valid_harmonic_hint(const HarmonicHint& hint) noexcept {
	if (hint.strength < 0.0 || hint.strength > 1.0) {
		return false;
	}

	for (const Pitch& pitch : hint.chord_tones) {
		if (!is_valid_pitch(pitch)) {
			return false;
		}
	}

	return !hint.bass.has_value() || is_valid_pitch(*hint.bass);
}

struct MusicalContext {
	std::vector<NoteEvent> history;

	TimeSignature time_signature{4, 4, {2, 2}};
	std::optional<HarmonicHint> harmonic_hint;

	std::deque<std::vector<std::int16_t>> chromatic_interval_motifs;
	std::deque<std::vector<std::int16_t>> diatonic_step_motifs;
	std::deque<std::vector<std::int8_t>> contour_motifs;
	std::deque<std::vector<Rational>> rhythm_motifs;

	Rational elapsed_notated_time{0, 1};
	std::uint32_t events_seen = 0;
};

} // namespace prediction
