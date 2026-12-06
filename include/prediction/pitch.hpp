#pragma once

#include <cstdint>

namespace prediction {

using MidiPitch = std::int16_t;

inline constexpr MidiPitch midi_pitch_min = 0;
inline constexpr MidiPitch midi_pitch_max = 127;

constexpr bool is_valid_midi_pitch(MidiPitch pitch) noexcept {
	return pitch >= midi_pitch_min &&
		pitch <= midi_pitch_max;
}

constexpr std::int8_t midi_pitch_class(MidiPitch pitch) noexcept {
	return is_valid_midi_pitch(pitch)
		? static_cast<std::int8_t>(pitch % 12)
		: static_cast<std::int8_t>(-1);
}

} // namespace prediction
