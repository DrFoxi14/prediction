#pragma once

#include <cstdint>

namespace prediction {

enum class Letter : std::uint8_t {
	C, D, E, F, G, A, B
};

enum class Accidental : std::int8_t {
	DoubleFlat = -2,
	Flat = -1,
	Natural = 0,
	Sharp = 1,
	DoubleSharp = 2
};

struct SpelledPitch {
	Letter letter = Letter::C;
	Accidental accidental = Accidental::Natural;
	std::int8_t octave = 4;
};

struct Pitch {
	SpelledPitch spelling;
	std::int16_t midi = 60;
	std::int8_t pitch_class = 0;
};

constexpr int natural_pitch_class(Letter letter) noexcept {
	switch (letter) {
		case Letter::C: return 0;
		case Letter::D: return 2;
		case Letter::E: return 4;
		case Letter::F: return 5;
		case Letter::G: return 7;
		case Letter::A: return 9;
		case Letter::B: return 11;
	}
	return -1;
}

constexpr int positive_modulo_12(int value) noexcept {
	const int remainder = value % 12;
	return remainder < 0 ? remainder + 12 : remainder;
}

constexpr int pitch_class_from_spelling(const SpelledPitch& spelling) noexcept {
	return positive_modulo_12(
		natural_pitch_class(spelling.letter) +
		static_cast<int>(spelling.accidental)
	);
}

// Scientific pitch notation: C4 is MIDI 60.
constexpr int midi_from_spelling(const SpelledPitch& spelling) noexcept {
	return 12 * (static_cast<int>(spelling.octave) + 1) +
		natural_pitch_class(spelling.letter) +
		static_cast<int>(spelling.accidental);
}

constexpr bool is_valid_pitch(const Pitch& pitch) noexcept {
	const int accidental = static_cast<int>(pitch.spelling.accidental);
	const int natural = natural_pitch_class(pitch.spelling.letter);

	return natural >= 0 &&
		accidental >= -2 &&
		accidental <= 2 &&
		pitch.pitch_class >= 0 &&
		pitch.pitch_class < 12 &&
		pitch.pitch_class == pitch_class_from_spelling(pitch.spelling) &&
		pitch.midi == midi_from_spelling(pitch.spelling);
}

} // namespace prediction
