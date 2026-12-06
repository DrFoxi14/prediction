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

struct NoteEvent {
	EventType type = EventType::Note;
	std::optional<Pitch> pitch;

	Duration duration;
	MetricPosition position;

	std::uint8_t velocity = 0;
	bool tied_from_previous = false;
	bool tied_to_next = false;
};

inline bool is_valid_event(
	const NoteEvent& event,
	const TimeSignature& time_signature
) noexcept {
	if (!is_valid_duration(event.duration) ||
		!is_valid_metric_position(event.position, time_signature) ||
		event.velocity > 127) {
		return false;
	}

	Rational event_end;
	Rational measure_length;

	if (!checked_add(
		event.position.offset,
		event.duration.value,
		event_end
	) ||
		!make_rational(
			static_cast<std::int64_t>(time_signature.numerator),
			static_cast<std::int64_t>(time_signature.denominator),
			measure_length
		) ||
		!rational_less_equal(event_end, measure_length)) {
		return false;
	}

	switch (event.type) {
		case EventType::Note:
			return event.pitch.has_value() &&
				is_valid_pitch(*event.pitch);

		case EventType::Rest:
			return !event.pitch.has_value() &&
				event.velocity == 0 &&
				!event.tied_from_previous &&
				!event.tied_to_next;
	}

	return false;
}

} // namespace prediction
