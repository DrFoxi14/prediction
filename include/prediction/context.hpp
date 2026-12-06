#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>
#include <optional>
#include <vector>

#include "event.hpp"
#include "tonality.hpp"

namespace prediction {

struct HarmonicHint {
	std::vector<Pitch> chord_tones;
	std::optional<Pitch> bass;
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

	for (const Pitch& pitch : hint.chord_tones) {
		if (!is_valid_pitch(pitch)) {
			return false;
		}
	}

	return !hint.bass.has_value() || is_valid_pitch(*hint.bass);
}

struct TimeSignatureChange {
	std::uint16_t effective_measure_index = 0;
	TimeSignature time_signature;
};

class TimeSignatureTimeline {
public:
	TimeSignatureTimeline()
		: changes_{{0, TimeSignature{4, 4, {2, 2}}}} {
	}

	const TimeSignature* at_measure(
		std::uint16_t measure_index
	) const noexcept {
		auto iterator = std::upper_bound(
			changes_.begin(),
			changes_.end(),
			measure_index,
			[](
				std::uint16_t requested_measure,
				const TimeSignatureChange& change
			) {
				return requested_measure <
					change.effective_measure_index;
			}
		);

		if (iterator == changes_.begin()) {
			return nullptr;
		}

		--iterator;
		return &iterator->time_signature;
	}

	bool set_change(
		std::uint16_t effective_measure_index,
		const TimeSignature& time_signature
	) {
		if (!is_valid_time_signature(time_signature)) {
			return false;
		}

		auto iterator = std::lower_bound(
			changes_.begin(),
			changes_.end(),
			effective_measure_index,
			[](
				const TimeSignatureChange& change,
				std::uint16_t requested_measure
			) {
				return change.effective_measure_index <
					requested_measure;
			}
		);

		if (iterator != changes_.end() &&
			iterator->effective_measure_index ==
				effective_measure_index) {
			iterator->time_signature = time_signature;
			return true;
		}

		changes_.insert(
			iterator,
			TimeSignatureChange{
				effective_measure_index,
				time_signature
			}
		);
		return true;
	}

	const std::vector<TimeSignatureChange>& changes() const noexcept {
		return changes_;
	}

private:
	std::vector<TimeSignatureChange> changes_;
};

enum class TendencyType : std::uint8_t {
	None,
	LeadingTone,
	Suspension,
	ChordToneResolution,
	Other
};

struct TendencyState {
	TendencyType type = TendencyType::None;
	std::optional<Pitch> target_pitch;
	double unresolved_tendency = 0.0;
};

inline bool is_valid_tendency_state(
	const TendencyState& state
) noexcept {
	if (!std::isfinite(state.unresolved_tendency) ||
		state.unresolved_tendency < 0.0 ||
		state.unresolved_tendency > 1.0) {
		return false;
	}

	if (state.target_pitch.has_value() &&
		!is_valid_pitch(*state.target_pitch)) {
		return false;
	}

	return static_cast<unsigned int>(state.type) <=
		static_cast<unsigned int>(TendencyType::Other);
}

struct MusicalContext {
	std::vector<NoteEvent> history;

	TimeSignatureTimeline meter_timeline;
	TonalState tonal_state;
	std::optional<HarmonicHint> harmonic_hint;
	TendencyState tendency_state;

	std::deque<std::vector<std::int16_t>> chromatic_interval_motifs;
	std::deque<std::vector<std::int8_t>> contour_motifs;
	std::deque<std::vector<Rational>> rhythm_motifs;

	Rational elapsed_notated_time{0, 1};
	std::uint32_t events_seen = 0;

	const TimeSignature* time_signature_for(
		std::uint16_t measure_index
	) const noexcept {
		return meter_timeline.at_measure(measure_index);
	}
};

} // namespace prediction
