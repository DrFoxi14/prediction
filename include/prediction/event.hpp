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

struct MusicalEvent {
	EventType type = EventType::Note;
	std::optional<std::int16_t> midi_pitch;

	Rational onset{0, 1};
	Rational duration{1, 1};

	std::uint8_t velocity = 0;
};

inline bool is_valid_event(const MusicalEvent& event) noexcept {
	if (!is_canonical_rational(event.onset) ||
		event.onset.num < 0 ||
		!is_positive_rational(event.duration)) {
		return false;
	}

	Rational event_end;
	if (!checked_add(event.onset, event.duration, event_end)) {
		return false;
	}

	switch (event.type) {
		case EventType::Note:
			return event.midi_pitch.has_value() &&
				is_valid_midi_pitch(*event.midi_pitch) &&
				event.velocity <= 127;

		case EventType::Rest:
			return !event.midi_pitch.has_value() &&
				event.velocity == 0;
	}

	return false;
}

inline bool same_predicted_event(
	const MusicalEvent& left,
	const MusicalEvent& right
) noexcept {
	if (left.type != right.type ||
		left.midi_pitch != right.midi_pitch) {
		return false;
	}

	return rational_equal(left.onset, right.onset) &&
		rational_equal(left.duration, right.duration);
}

} // namespace prediction
