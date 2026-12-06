#pragma once

#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

#include "adaptation.hpp"
#include "event.hpp"
#include "memory.hpp"
#include "rhythm.hpp"
#include "tonality.hpp"

namespace prediction {

struct HarmonicHint {
	std::vector<std::int16_t> chord_tones;
	std::optional<std::int16_t> bass_midi_pitch;
	double strength = 1.0;
};

inline bool is_valid_harmonic_hint(
	const HarmonicHint& hint
) noexcept {
	if (!std::isfinite(hint.strength) ||
		hint.strength < 0.0 ||
		hint.strength > 1.0) {
		return false;
	}

	for (const std::int16_t pitch : hint.chord_tones) {
		if (!is_valid_midi_pitch(pitch)) {
			return false;
		}
	}

	return !hint.bass_midi_pitch.has_value() ||
		is_valid_midi_pitch(*hint.bass_midi_pitch);
}

struct MusicalContext {
	std::vector<MusicalEvent> history;

	std::optional<MeterHint> meter_hint;
	std::optional<HarmonicHint> harmonic_hint;

	TonalState tonal_state;
	StructuralMemory structural_memory;

	EffectiveLayerWeights effective_weights;
	LayerSurprise last_surprise;
	bool has_last_surprise = false;
	std::uint64_t revision = 0;
};

} // namespace prediction
