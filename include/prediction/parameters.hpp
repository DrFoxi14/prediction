#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "rhythm.hpp"

namespace prediction {

inline constexpr double parameter_weight_tolerance = 1.0e-9;

struct LayerWeights {
	double micro = 1.0;
	double gravity = 1.0;
	double memory = 1.0;
};

struct MicroParameters {
	double directional_weight = 0.45;
	double step_weight = 0.25;
	double rhythmic_weight = 0.30;

	double repetition_step_score = 0.45;
	double step_decay = 0.25;

	std::int16_t leap_threshold_semitones = 5;
	double leap_growth_rate = 0.35;
	double return_step_decay = 1.0;
	double inertia_leap_attenuation = 0.70;
	double inertia_attenuation_rate = 0.25;

	double rhythmic_ratio_decay = 0.50;
	double pulse_group_completion_weight = 0.35;
	double pulse_group_completion_decay = 6.0;

	double rest_rhythm_weight = 0.50;
	double rest_propensity_weight = 0.50;
	double rest_base_score = 0.15;
	double rest_weak_position_weight = 0.35;
	double rest_phrase_boundary_weight = 0.35;
	double rest_pattern_weight = 0.15;
};

struct GravityParameters {
	double stability_weight = 0.65;
	double resolution_weight = 0.35;

	double tonal_memory_decay = 0.08;
	double metric_evidence_weight = 0.50;
	double tonal_prior_mass = 1.0;
	double tonal_temperature = 1.0;
	double harmonic_hint_weight = 0.50;

	double stability_base = 0.15;
	double stability_metric_weight = 0.55;
	double stability_duration_weight = 0.30;
	double neutral_stability = 0.50;

	double tension_instability_weight = 0.40;
	double tension_unresolved_weight = 0.35;
	double tension_leap_weight = 0.25;
	double leap_displacement_range = 12.0;
};

struct MemoryParameters {
	double motif_weight = 0.65;
	double contour_weight = 0.15;
	double rhythmic_pattern_weight = 0.20;

	double rhythm_distance_max = 1.0;
	double recency_decay = 0.10;

	unsigned min_motif_length = 3;
	unsigned max_motif_length = 8;
	unsigned max_stored_motifs = 128;
};

struct CandidateGeneratorParameters {
	std::int16_t midi_min = 36;
	std::int16_t midi_max = 96;
	std::uint8_t pitch_window_below = 12;
	std::uint8_t pitch_window_above = 12;

	std::vector<Rational> duration_vocabulary{
		{1, 1},
		{1, 2},
		{3, 8},
		{1, 4},
		{3, 16},
		{1, 8},
		{1, 16},
		{1, 12}
	};

	bool include_rests = true;
	bool include_harmonic_tones = true;
	unsigned max_pitch_candidates = 128;
	unsigned max_event_candidates = 512;
};

struct InfillParameters {
	double left_boundary_weight = 0.50;
	double right_boundary_weight = 0.50;

	unsigned beam_width = 64;
	unsigned max_missing_events = 16;
	unsigned max_candidates_per_step = 128;
};

struct EngineParameters {
	LayerWeights weights;
	MicroParameters micro;
	GravityParameters gravity;
	MemoryParameters memory;
	CandidateGeneratorParameters candidates;
	InfillParameters infill;

	double scoring_temperature = 0.25;
	unsigned top_k = 5;
	bool debug_explanations = false;
};

namespace detail {

inline bool finite_nonnegative(double value) noexcept {
	return std::isfinite(value) && value >= 0.0;
}

inline bool finite_unit_interval(double value) noexcept {
	return std::isfinite(value) && value >= 0.0 && value <= 1.0;
}

inline bool sum_is_one(double first, double second) noexcept {
	return std::isfinite(first) &&
		std::isfinite(second) &&
		std::isfinite(first + second) &&
		std::abs(first + second - 1.0) <=
			parameter_weight_tolerance;
}

inline bool sum_is_one(
	double first,
	double second,
	double third
) noexcept {
	return std::isfinite(first) &&
		std::isfinite(second) &&
		std::isfinite(third) &&
		std::isfinite(first + second + third) &&
		std::abs(first + second + third - 1.0) <=
			parameter_weight_tolerance;
}

} // namespace detail

inline bool is_valid_engine_parameters(
	const EngineParameters& parameters
) noexcept {
	const LayerWeights& layer = parameters.weights;
	const double layer_sum = layer.micro + layer.gravity + layer.memory;

	if (!detail::finite_nonnegative(layer.micro) ||
		!detail::finite_nonnegative(layer.gravity) ||
		!detail::finite_nonnegative(layer.memory) ||
		!std::isfinite(layer_sum) ||
		layer_sum <= 0.0) {
		return false;
	}

	const MicroParameters& micro = parameters.micro;
	if (!detail::sum_is_one(
		micro.directional_weight,
		micro.step_weight,
		micro.rhythmic_weight
	) ||
		!detail::finite_unit_interval(micro.repetition_step_score) ||
		!detail::finite_nonnegative(micro.step_decay) ||
		micro.leap_threshold_semitones < 1 ||
		!detail::finite_nonnegative(micro.leap_growth_rate) ||
		!detail::finite_nonnegative(micro.return_step_decay) ||
		!detail::finite_unit_interval(
			micro.inertia_leap_attenuation
		) ||
		!detail::finite_nonnegative(
			micro.inertia_attenuation_rate
		) ||
		!detail::finite_nonnegative(micro.rhythmic_ratio_decay) ||
		!detail::finite_unit_interval(
			micro.pulse_group_completion_weight
		) ||
		!detail::finite_nonnegative(
			micro.pulse_group_completion_decay
		) ||
		!detail::sum_is_one(
			micro.rest_rhythm_weight,
			micro.rest_propensity_weight
		) ||
		!detail::finite_nonnegative(micro.rest_base_score) ||
		!detail::finite_nonnegative(
			micro.rest_weak_position_weight
		) ||
		!detail::finite_nonnegative(
			micro.rest_phrase_boundary_weight
		) ||
		!detail::finite_nonnegative(micro.rest_pattern_weight) ||
		!detail::sum_is_one(
			micro.rest_base_score,
			micro.rest_weak_position_weight,
			micro.rest_phrase_boundary_weight +
				micro.rest_pattern_weight
		)) {
		return false;
	}

	const GravityParameters& gravity = parameters.gravity;
	if (!detail::sum_is_one(
		gravity.stability_weight,
		gravity.resolution_weight
	) ||
		!detail::finite_nonnegative(gravity.tonal_memory_decay) ||
		!detail::finite_nonnegative(
			gravity.metric_evidence_weight
		) ||
		!std::isfinite(gravity.tonal_prior_mass) ||
		gravity.tonal_prior_mass <= 0.0 ||
		!std::isfinite(gravity.tonal_temperature) ||
		gravity.tonal_temperature <= 0.0 ||
		!detail::finite_nonnegative(gravity.harmonic_hint_weight) ||
		!detail::finite_nonnegative(gravity.stability_base) ||
		!detail::finite_nonnegative(
			gravity.stability_metric_weight
		) ||
		!detail::finite_nonnegative(
			gravity.stability_duration_weight
		) ||
		!std::isfinite(
			gravity.stability_base +
			gravity.stability_metric_weight +
			gravity.stability_duration_weight
		) ||
		!detail::finite_unit_interval(gravity.neutral_stability) ||
		!detail::sum_is_one(
			gravity.tension_instability_weight,
			gravity.tension_unresolved_weight,
			gravity.tension_leap_weight
		) ||
		!std::isfinite(gravity.leap_displacement_range) ||
		gravity.leap_displacement_range <= 0.0) {
		return false;
	}

	const MemoryParameters& memory = parameters.memory;
	if (!detail::sum_is_one(
		memory.motif_weight,
		memory.contour_weight,
		memory.rhythmic_pattern_weight
	) ||
		!std::isfinite(memory.rhythm_distance_max) ||
		memory.rhythm_distance_max <= 0.0 ||
		!detail::finite_nonnegative(memory.recency_decay) ||
		memory.min_motif_length == 0 ||
		memory.max_motif_length < memory.min_motif_length ||
		memory.max_stored_motifs == 0) {
		return false;
	}

	const CandidateGeneratorParameters& candidates =
		parameters.candidates;
	if (candidates.midi_min < 0 ||
		candidates.midi_max > 127 ||
		candidates.midi_min > candidates.midi_max ||
		candidates.duration_vocabulary.empty() ||
		candidates.max_pitch_candidates == 0 ||
		candidates.max_event_candidates == 0) {
		return false;
	}

	for (std::size_t index = 0;
		index < candidates.duration_vocabulary.size();
		++index) {
		if (!is_positive_rational(
			candidates.duration_vocabulary[index]
		)) {
			return false;
		}

		for (std::size_t other = index + 1;
			other < candidates.duration_vocabulary.size();
			++other) {
			if (rational_equal(
				candidates.duration_vocabulary[index],
				candidates.duration_vocabulary[other]
			)) {
				return false;
			}
		}
	}

	const InfillParameters& infill = parameters.infill;
	const double boundary_weight_sum =
		infill.left_boundary_weight +
		infill.right_boundary_weight;

	if (!detail::finite_nonnegative(infill.left_boundary_weight) ||
		!detail::finite_nonnegative(infill.right_boundary_weight) ||
		!std::isfinite(boundary_weight_sum) ||
		boundary_weight_sum <= 0.0 ||
		infill.beam_width == 0 ||
		infill.max_missing_events == 0 ||
		infill.max_candidates_per_step == 0) {
		return false;
	}

	return std::isfinite(parameters.scoring_temperature) &&
		parameters.scoring_temperature > 0.0 &&
		parameters.top_k > 0;
}

} // namespace prediction
