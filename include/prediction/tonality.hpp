#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "pitch.hpp"
#include "rhythm.hpp"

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

enum class HarmonyRole : std::uint8_t {
	Unknown,
	Tonic,
	Predominant,
	Dominant
};

struct KeyHypothesis {
	std::uint8_t tonic_pitch_class = 0;
	Mode mode = Mode::Ionian;
};

struct TonalHypothesisProbability {
	KeyHypothesis hypothesis;
	double probability = 0.0;
	double normalized_evidence = 0.0;
};

struct HarmonicFunctionState {
	// Scale degree 0 means unknown; otherwise 1 through 7.
	std::uint8_t scale_degree = 0;
	HarmonyRole role = HarmonyRole::Unknown;
	double confidence = 0.0;
};

struct PulseState {
	std::optional<Rational> beat_period;
	Rational phase{0, 1};
	double confidence = 0.0;

	std::vector<std::uint8_t> pulse_grouping;
	double phrase_boundary_strength = 0.0;
	std::uint32_t events_in_phrase = 0;
	bool phase_unknown = true;
};

struct TendencyState {
	bool active = false;
	std::optional<std::uint8_t> target_pitch_class;
	std::optional<std::uint8_t> target_scale_degree;
	double strength = 0.0;
};

struct TonalState {
	std::vector<TonalHypothesisProbability> distribution;
	std::optional<KeyHypothesis> dominant_hypothesis;
	double entropy = 1.0;

	HarmonicFunctionState harmonic_function;
	TendencyState tendency;
	PulseState pulse_state;
};

inline bool is_valid_key_hypothesis(
	const KeyHypothesis& hypothesis
) noexcept {
	return hypothesis.tonic_pitch_class < 12 &&
		static_cast<unsigned int>(hypothesis.mode) <=
			static_cast<unsigned int>(Mode::Locrian);
}

struct KeyHypothesisLess {
	constexpr bool operator()(
		const KeyHypothesis& left,
		const KeyHypothesis& right
	) const noexcept {
		if (left.tonic_pitch_class != right.tonic_pitch_class) {
			return left.tonic_pitch_class < right.tonic_pitch_class;
		}

		return static_cast<std::uint8_t>(left.mode) <
			static_cast<std::uint8_t>(right.mode);
	}
};

inline bool same_key_hypothesis(
	const KeyHypothesis& left,
	const KeyHypothesis& right
) noexcept {
	return left.tonic_pitch_class == right.tonic_pitch_class &&
		left.mode == right.mode;
}

inline bool is_valid_pulse_state(const PulseState& state) noexcept {
	if (!is_canonical_rational(state.phase) ||
		state.phase.num < 0 ||
		!std::isfinite(state.confidence) ||
		state.confidence < 0.0 ||
		state.confidence > 1.0 ||
		!std::isfinite(state.phrase_boundary_strength) ||
		state.phrase_boundary_strength < 0.0 ||
		state.phrase_boundary_strength > 1.0) {
		return false;
	}

	if (state.beat_period.has_value()) {
		int phase_comparison = 0;
		if (!is_positive_rational(*state.beat_period) ||
			!rational_compare(
				state.phase,
				*state.beat_period,
				phase_comparison
			) ||
			phase_comparison >= 0) {
			return false;
		}
	}

	for (const std::uint8_t group : state.pulse_grouping) {
		if (group == 0) {
			return false;
		}
	}

	return true;
}

inline bool is_valid_harmonic_function(
	const HarmonicFunctionState& state
) noexcept {
	return state.scale_degree <= 7 &&
		static_cast<unsigned int>(state.role) <=
			static_cast<unsigned int>(HarmonyRole::Dominant) &&
		std::isfinite(state.confidence) &&
		state.confidence >= 0.0 &&
		state.confidence <= 1.0 &&
		(state.scale_degree != 0 ||
			state.role == HarmonyRole::Unknown);
}

inline bool is_valid_tendency_state(
	const TendencyState& state
) noexcept {
	if (!std::isfinite(state.strength) ||
		state.strength < 0.0 ||
		state.strength > 1.0 ||
		(state.target_pitch_class.has_value() &&
			*state.target_pitch_class >= 12) ||
		(state.target_scale_degree.has_value() &&
			(*state.target_scale_degree == 0 ||
				*state.target_scale_degree > 7))) {
		return false;
	}
	return !state.active ||
		(state.strength > 0.0 &&
			(state.target_pitch_class.has_value() ||
				state.target_scale_degree.has_value()));
}

inline bool is_valid_tonal_state(const TonalState& state) noexcept {
	if (!std::isfinite(state.entropy) ||
		state.entropy < 0.0 ||
		state.entropy > 1.0 ||
		!is_valid_harmonic_function(state.harmonic_function) ||
		!is_valid_tendency_state(state.tendency) ||
		!is_valid_pulse_state(state.pulse_state)) {
		return false;
	}

	double probability_sum = 0.0;
	bool dominant_found = !state.dominant_hypothesis.has_value();
	double dominant_probability = -1.0;

	if (state.dominant_hypothesis.has_value() &&
		!is_valid_key_hypothesis(*state.dominant_hypothesis)) {
		return false;
	}

	for (std::size_t index = 0;
		index < state.distribution.size();
		++index) {
		const TonalHypothesisProbability& item =
			state.distribution[index];

		if (!is_valid_key_hypothesis(item.hypothesis) ||
			!std::isfinite(item.probability) ||
			item.probability < 0.0 ||
			item.probability > 1.0 ||
			!std::isfinite(item.normalized_evidence)) {
			return false;
		}

		for (std::size_t other = index + 1;
			other < state.distribution.size();
			++other) {
			if (same_key_hypothesis(
				item.hypothesis,
				state.distribution[other].hypothesis
			)) {
				return false;
			}
		}

		probability_sum += item.probability;

		if (state.dominant_hypothesis.has_value() &&
			same_key_hypothesis(
				item.hypothesis,
				*state.dominant_hypothesis
			)) {
			dominant_found = true;
			dominant_probability = item.probability;
		}
	}

	if (!dominant_found) {
		return false;
	}

	if (state.distribution.empty()) {
		return !state.dominant_hypothesis.has_value();
	}

	if (!state.dominant_hypothesis.has_value()) {
		return false;
	}

	for (const TonalHypothesisProbability& item : state.distribution) {
		if (item.probability > dominant_probability) {
			return false;
		}
	}

	return std::isfinite(probability_sum) &&
		std::abs(probability_sum - 1.0) <=
			tonal_probability_tolerance;
}

} // namespace prediction
