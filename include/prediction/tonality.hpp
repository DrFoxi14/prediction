#pragma once

#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

#include "pitch.hpp"

namespace prediction {

inline constexpr double tonal_probability_tolerance = 1.0e-9;

enum class Mode : std::uint8_t {
	Ionian,
	Dorian,
	Phrygian,
	Lydian,
	Mixolydian,
	Aeolian,
	Locrian
};

struct KeyHypothesis {
	Letter tonic_letter = Letter::C;
	Accidental tonic_accidental = Accidental::Natural;
	Mode mode = Mode::Ionian;
};

struct KeySignaturePrior {
	// Conventional circle-of-fifths count: -7 flats through +7 sharps.
	std::int8_t fifths = 0;
	Mode mode = Mode::Ionian;
	double strength = 1.0;
};

struct TonalHypothesisProbability {
	KeyHypothesis hypothesis;
	double probability = 0.0;
	double normalized_evidence = 0.0;
};

struct TonalState {
	std::vector<TonalHypothesisProbability> distribution;
	std::optional<KeyHypothesis> dominant_hypothesis;
	double entropy = 1.0;

	std::optional<KeySignaturePrior> key_signature_prior;

	bool anacrusis = false;
	bool pickup_phase_unknown = false;
};

inline bool is_valid_key_hypothesis(
	const KeyHypothesis& hypothesis
) noexcept {
	const int accidental =
		static_cast<int>(hypothesis.tonic_accidental);
	const int natural = natural_pitch_class(hypothesis.tonic_letter);

	return natural >= 0 &&
		accidental >= -2 &&
		accidental <= 2 &&
		static_cast<unsigned int>(hypothesis.mode) <=
			static_cast<unsigned int>(Mode::Locrian);
}

struct KeyHypothesisLess {
	constexpr bool operator()(
		const KeyHypothesis& left,
		const KeyHypothesis& right
	) const noexcept {
		if (left.tonic_letter != right.tonic_letter) {
			return static_cast<std::uint8_t>(left.tonic_letter) <
				static_cast<std::uint8_t>(right.tonic_letter);
		}

		if (left.tonic_accidental != right.tonic_accidental) {
			return static_cast<std::int8_t>(left.tonic_accidental) <
				static_cast<std::int8_t>(right.tonic_accidental);
		}

		return static_cast<std::uint8_t>(left.mode) <
			static_cast<std::uint8_t>(right.mode);
	}
};

inline bool is_valid_key_signature_prior(
	const KeySignaturePrior& prior
) noexcept {
	return prior.fifths >= -7 &&
		prior.fifths <= 7 &&
		static_cast<unsigned int>(prior.mode) <=
			static_cast<unsigned int>(Mode::Locrian) &&
		std::isfinite(prior.strength) &&
		prior.strength >= 0.0 &&
		prior.strength <= 1.0;
}

inline bool same_key_hypothesis(
	const KeyHypothesis& left,
	const KeyHypothesis& right
) noexcept {
	return left.tonic_letter == right.tonic_letter &&
		left.tonic_accidental == right.tonic_accidental &&
		left.mode == right.mode;
}

inline bool is_valid_tonal_state(const TonalState& state) noexcept {
	if (!std::isfinite(state.entropy) ||
		state.entropy < 0.0 ||
		state.entropy > 1.0) {
		return false;
	}

	if (state.key_signature_prior.has_value() &&
		!is_valid_key_signature_prior(*state.key_signature_prior)) {
		return false;
	}

	double probability_sum = 0.0;
	bool dominant_found = !state.dominant_hypothesis.has_value();

	for (const TonalHypothesisProbability& item : state.distribution) {
		if (!is_valid_key_hypothesis(item.hypothesis) ||
			!std::isfinite(item.probability) ||
			item.probability < 0.0 ||
			item.probability > 1.0 ||
			!std::isfinite(item.normalized_evidence)) {
			return false;
		}

		probability_sum += item.probability;

		if (state.dominant_hypothesis.has_value() &&
			same_key_hypothesis(
				item.hypothesis,
				*state.dominant_hypothesis
			)) {
			dominant_found = true;
		}
	}

	if (!dominant_found) {
		return false;
	}

	if (state.distribution.empty()) {
		return !state.dominant_hypothesis.has_value();
	}

	return std::isfinite(probability_sum) &&
		std::abs(probability_sum - 1.0) <=
			tonal_probability_tolerance;
}

} // namespace prediction
