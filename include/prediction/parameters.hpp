#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "adaptation.hpp"
#include "rhythm.hpp"

namespace prediction {

inline constexpr double parameter_weight_tolerance = 1.0e-9;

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

	double rhythmic_ratio_decay = 0.50;
	double pulse_group_completion_weight = 0.35;
	double pulse_group_completion_decay = 6.0;

	double rest_rhythm_weight = 0.50;
	double rest_propensity_weight = 0.50;
	double rest_base_weight = 0.15;
	double rest_weak_pulse_weight = 0.35;
	double rest_phrase_boundary_weight = 0.35;
	double rest_pattern_weight = 0.15;

	double neutral_direction_score = 0.50;
	double neutral_step_score = 0.50;
	double neutral_rhythm_score = 0.50;
	std::uint8_t step_base_semitones = 1;
	std::uint8_t leap_activation_offset_semitones = 1;
	double metric_phase_tolerance = 1.0e-9;
	unsigned rest_pattern_recent_events = 8;
	std::vector<std::uint8_t> recovery_step_semitones{1U, 2U};
};

enum class HarmonyRoleIndex : std::uint8_t {
	Unknown,
	Tonic,
	Predominant,
	Dominant,
	Count
};

struct PulseInferenceParameters {
	std::uint8_t max_ioi_subdivision = 4;
	unsigned max_recent_iois = 32;
	unsigned max_phrase_events = 64;

	double ioi_match_tolerance = 0.08;
	double minimum_ioi_match_tolerance = 1.0e-6;
	unsigned compound_group_size = 3;
	double pulse_recency_decay = 0.05;
	double duration_accent_weight = 0.35;
	double velocity_accent_weight = 0.15;
	double phrase_rest_gap_factor = 2.5;
	double phrase_symmetry_weight = 0.25;

	double interval_match_score_weight = 0.80;
	double accent_agreement_score_weight = 0.20;
	double aligned_accent_agreement = 1.0;
	double unaligned_accent_agreement = 0.25;
	double neutral_accent_agreement = 0.50;
	double duration_accent_log_scale = 3.0;
	double phase_start_fraction = 0.08;
	double phase_start_accent = 0.78;
	double phase_other_accent = 0.32;
	double confidence_base = 0.35;
	double confidence_margin_weight = 0.65;
	double phrase_rest_half_factor = 2.0;
	unsigned phrase_primary_period_events = 4;
	unsigned phrase_secondary_period_events = 2;
	double phrase_primary_boundary_score = 1.0;
	double phrase_secondary_boundary_score = 0.65;
	double phrase_other_boundary_score = 0.25;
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
	MetricAccentParameters metric_accent;

	std::array<double, 8> scale_degree_stability{{
		0.18, 1.0, 0.45, 0.78, 0.42, 0.90, 0.62, 0.30
	}};
	double out_of_scale_compatibility = 0.15;
	double in_scale_baseline = 0.52;
	double out_of_scale_baseline = 0.25;
	double duration_strength_log_scale = 3.0;
	double duration_evidence_min = 0.125;
	double duration_evidence_max = 8.0;
	double neutral_resolution = 0.50;
	double harmonic_hint_unlisted_score = 0.35;
	double harmonic_hint_bass_score = 0.75;
	double harmonic_hint_evidence_base = 0.50;
	double harmonic_hint_evidence_scale = 0.50;
	double leading_tendency_strength = 1.0;
	double leading_tone_to_tonic_semitones = 1.0;
	double subdominant_tendency_strength = 0.65;
	double minimum_tendency_strength = 0.05;

	std::array<std::array<double, 4>, 4>
		harmonic_transition_weights{{
			{{0.25, 0.25, 0.25, 0.25}},
			{{0.05, 0.45, 0.25, 0.25}},
			{{0.05, 0.25, 0.25, 0.45}},
			{{0.05, 0.55, 0.25, 0.15}}
		}};

	PulseInferenceParameters pulse;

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
	double neutral_score = 0.50;

	unsigned min_motif_order = 2;
	unsigned max_motif_order = 8;
	unsigned max_suffix_nodes = 8192;
	unsigned max_occurrences_per_node = 64;
	unsigned max_history_events = 4096;
};

struct AdaptationParameters {
	double adaptation_rate = 0.10;
	double effective_weight_min = 0.05;
	double effective_weight_max = 0.90;

	double pitch_surprise_decay = 0.50;
	double duration_surprise_decay = 0.50;
	double onset_surprise_decay = 0.50;
	double onset_time_scale = 1.0;
};

struct CandidateGeneratorParameters {
	std::int16_t midi_min = 0;
	std::int16_t midi_max = 127;
	std::uint8_t pitch_window_below = 12;
	std::uint8_t pitch_window_above = 12;

	// Durations are exact quarter-note beat values.
	std::vector<Rational> duration_vocabulary{
		{4, 1},
		{2, 1},
		{3, 2},
		{1, 1},
		{3, 4},
		{1, 2},
		{1, 4},
		{1, 3}
	};

	bool include_rests = true;
	bool include_harmonic_tones = true;
	double rest_candidate_fraction = 0.25;
	std::int16_t fallback_pitch = 60;
	std::uint8_t default_note_velocity = 80;
	unsigned max_pitch_candidates = 128;
	unsigned max_event_candidates = 512;
};

struct InfillParameters {
	double left_boundary_weight = 0.50;
	double right_boundary_weight = 0.50;
	double empty_boundary_score = 0.50;
	double rest_boundary_score = 0.55;
	std::uint8_t preferred_boundary_interval_semitones = 2;
	double boundary_interval_decay_semitones = 12.0;

	unsigned beam_width = 64;
	unsigned max_missing_events = 16;
	unsigned max_candidates_per_step = 128;
};

struct EngineParameters {
	LayerWeights base_weights;
	MicroParameters micro;
	GravityParameters gravity;
	MemoryParameters memory;
	AdaptationParameters adaptation;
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
	return finite_nonnegative(first) &&
		finite_nonnegative(second) &&
		std::isfinite(first + second) &&
		std::abs(first + second - 1.0) <=
			parameter_weight_tolerance;
}

inline bool sum_is_one(
	double first,
	double second,
	double third
) noexcept {
	return finite_nonnegative(first) &&
		finite_nonnegative(second) &&
		finite_nonnegative(third) &&
		std::isfinite(first + second + third) &&
		std::abs(first + second + third - 1.0) <=
			parameter_weight_tolerance;
}

} // namespace detail

inline bool is_valid_engine_parameters(
	const EngineParameters& parameters
) noexcept {
	const LayerWeights& base = parameters.base_weights;
	const double base_sum = base.micro + base.gravity + base.memory;

	if (!detail::finite_nonnegative(base.micro) ||
		!detail::finite_nonnegative(base.gravity) ||
		!detail::finite_nonnegative(base.memory) ||
		!std::isfinite(base_sum) ||
		base_sum <= 0.0) {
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
		micro.leap_threshold_semitones > 127 ||
		!detail::finite_nonnegative(micro.leap_growth_rate) ||
		!detail::finite_nonnegative(micro.return_step_decay) ||
		!detail::finite_unit_interval(
			micro.inertia_leap_attenuation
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
		!detail::finite_nonnegative(micro.rest_base_weight) ||
		!detail::finite_nonnegative(micro.rest_weak_pulse_weight) ||
		!detail::finite_nonnegative(
			micro.rest_phrase_boundary_weight
		) ||
		!detail::finite_nonnegative(micro.rest_pattern_weight) ||
		!detail::finite_unit_interval(micro.neutral_direction_score) ||
		!detail::finite_unit_interval(micro.neutral_step_score) ||
		!detail::finite_unit_interval(micro.neutral_rhythm_score) ||
		micro.step_base_semitones == 0U ||
		micro.step_base_semitones > 127U ||
		micro.leap_activation_offset_semitones == 0U ||
		micro.leap_activation_offset_semitones > 127U ||
		!std::isfinite(micro.metric_phase_tolerance) ||
		micro.metric_phase_tolerance < 0.0 ||
		micro.metric_phase_tolerance > 0.5 ||
		micro.rest_pattern_recent_events == 0 ||
		micro.recovery_step_semitones.empty() ||
		!detail::sum_is_one(
			micro.rest_base_weight,
			micro.rest_weak_pulse_weight,
			micro.rest_phrase_boundary_weight +
				micro.rest_pattern_weight
		)) {
		return false;
	}

	const GravityParameters& gravity = parameters.gravity;
	for (const std::uint8_t recovery_step :
		micro.recovery_step_semitones) {
		if (recovery_step == 0U || recovery_step > 127U) {
			return false;
		}
	}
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
		!detail::finite_unit_interval(gravity.harmonic_hint_weight) ||
		!detail::finite_unit_interval(gravity.stability_base) ||
		!detail::finite_unit_interval(
			gravity.stability_metric_weight
		) ||
		!detail::finite_unit_interval(
			gravity.stability_duration_weight
		) ||
		!detail::sum_is_one(
			gravity.stability_base,
			gravity.stability_metric_weight,
			gravity.stability_duration_weight
		) ||
		!detail::finite_unit_interval(gravity.neutral_stability) ||
		!is_valid_metric_accent_parameters(gravity.metric_accent) ||
		!detail::finite_unit_interval(gravity.out_of_scale_compatibility) ||
		!detail::finite_unit_interval(gravity.in_scale_baseline) ||
		!detail::finite_unit_interval(gravity.out_of_scale_baseline) ||
		!std::isfinite(gravity.duration_strength_log_scale) ||
		gravity.duration_strength_log_scale <= 0.0 ||
		!std::isfinite(gravity.duration_evidence_min) ||
		gravity.duration_evidence_min <= 0.0 ||
		!std::isfinite(gravity.duration_evidence_max) ||
		gravity.duration_evidence_max < gravity.duration_evidence_min ||
		!detail::finite_unit_interval(gravity.neutral_resolution) ||
		!detail::finite_unit_interval(gravity.harmonic_hint_unlisted_score) ||
		!detail::finite_unit_interval(gravity.harmonic_hint_bass_score) ||
		!detail::finite_unit_interval(gravity.harmonic_hint_evidence_base) ||
		!detail::finite_unit_interval(gravity.harmonic_hint_evidence_scale) ||
		!detail::finite_unit_interval(gravity.leading_tendency_strength) ||
		!std::isfinite(gravity.leading_tone_to_tonic_semitones) ||
		gravity.leading_tone_to_tonic_semitones <= 0.0 ||
		gravity.leading_tone_to_tonic_semitones >= 12.0 ||
		!detail::finite_unit_interval(gravity.subdominant_tendency_strength) ||
		!detail::finite_unit_interval(gravity.minimum_tendency_strength) ||
		!detail::sum_is_one(
			gravity.tension_instability_weight,
			gravity.tension_unresolved_weight,
			gravity.tension_leap_weight
		) ||
		!std::isfinite(gravity.leap_displacement_range) ||
		gravity.leap_displacement_range <= 0.0) {
		return false;
	}

	for (const double stability :
		gravity.scale_degree_stability) {
		if (!detail::finite_unit_interval(stability)) {
			return false;
		}
	}

	for (const auto& row : gravity.harmonic_transition_weights) {
		double row_sum = 0.0;

		for (const double value : row) {
			if (!detail::finite_unit_interval(value)) {
				return false;
			}
			row_sum += value;
		}

		if (!std::isfinite(row_sum) ||
			std::abs(row_sum - 1.0) >
				parameter_weight_tolerance) {
			return false;
		}
	}

	const PulseInferenceParameters& pulse = gravity.pulse;
	if (pulse.max_ioi_subdivision == 0 ||
		pulse.max_recent_iois == 0 ||
		pulse.max_phrase_events == 0 ||
		!detail::finite_unit_interval(pulse.ioi_match_tolerance) ||
		!std::isfinite(pulse.minimum_ioi_match_tolerance) ||
		pulse.minimum_ioi_match_tolerance <= 0.0 ||
		pulse.minimum_ioi_match_tolerance > 1.0 ||
		pulse.compound_group_size == 0U ||
		pulse.compound_group_size > 255U ||
		!detail::finite_nonnegative(pulse.pulse_recency_decay) ||
		!detail::finite_nonnegative(pulse.duration_accent_weight) ||
		!detail::finite_nonnegative(pulse.velocity_accent_weight) ||
		!std::isfinite(
			pulse.duration_accent_weight +
			pulse.velocity_accent_weight
		) ||
		!std::isfinite(pulse.phrase_rest_gap_factor) ||
		pulse.phrase_rest_gap_factor <= 0.0 ||
		!detail::finite_unit_interval(pulse.phrase_symmetry_weight) ||
		!detail::sum_is_one(
			pulse.interval_match_score_weight,
			pulse.accent_agreement_score_weight
		) ||
		!detail::finite_unit_interval(
			pulse.aligned_accent_agreement
		) ||
		!detail::finite_unit_interval(
			pulse.unaligned_accent_agreement
		) ||
		!detail::finite_unit_interval(pulse.neutral_accent_agreement) ||
		!std::isfinite(pulse.duration_accent_log_scale) ||
		pulse.duration_accent_log_scale <= 0.0 ||
		!detail::finite_unit_interval(pulse.phase_start_fraction) ||
		!detail::finite_unit_interval(pulse.phase_start_accent) ||
		!detail::finite_unit_interval(pulse.phase_other_accent) ||
		!detail::sum_is_one(
			pulse.confidence_base,
			pulse.confidence_margin_weight
		) ||
		!std::isfinite(pulse.phrase_rest_half_factor) ||
		pulse.phrase_rest_half_factor <= 0.0 ||
		pulse.phrase_primary_period_events == 0 ||
		pulse.phrase_secondary_period_events == 0 ||
		pulse.phrase_primary_period_events ==
			pulse.phrase_secondary_period_events ||
		!detail::finite_unit_interval(
			pulse.phrase_primary_boundary_score
		) ||
		!detail::finite_unit_interval(
			pulse.phrase_secondary_boundary_score
		) ||
		!detail::finite_unit_interval(
			pulse.phrase_other_boundary_score
		)) {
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
		!detail::finite_unit_interval(memory.neutral_score) ||
		memory.min_motif_order == 0 ||
		memory.max_motif_order < memory.min_motif_order ||
		memory.max_suffix_nodes == 0 ||
		memory.max_occurrences_per_node == 0 ||
		memory.max_history_events == 0) {
		return false;
	}

	const AdaptationParameters& adaptation = parameters.adaptation;
	if (!detail::finite_unit_interval(adaptation.adaptation_rate) ||
		!detail::finite_unit_interval(
			adaptation.effective_weight_min
		) ||
		!detail::finite_unit_interval(
			adaptation.effective_weight_max
		) ||
		adaptation.effective_weight_min >
			adaptation.effective_weight_max ||
		3.0 * adaptation.effective_weight_min > 1.0 ||
		3.0 * adaptation.effective_weight_max < 1.0 ||
		!detail::finite_nonnegative(
			adaptation.pitch_surprise_decay
		) ||
		!detail::finite_nonnegative(
			adaptation.duration_surprise_decay
		) ||
		!detail::finite_nonnegative(
			adaptation.onset_surprise_decay
		) ||
		!std::isfinite(adaptation.onset_time_scale) ||
		adaptation.onset_time_scale <= 0.0) {
		return false;
	}

	const CandidateGeneratorParameters& candidates =
		parameters.candidates;
	if (candidates.midi_min < 0 ||
		candidates.midi_max > 127 ||
		candidates.midi_min > candidates.midi_max ||
		candidates.fallback_pitch < candidates.midi_min ||
		candidates.fallback_pitch > candidates.midi_max ||
		!detail::finite_unit_interval(
			candidates.rest_candidate_fraction
		) ||
		candidates.pitch_window_below > 127U ||
		candidates.pitch_window_above > 127U ||
		static_cast<unsigned int>(candidates.default_note_velocity) >
			127U ||
		candidates.duration_vocabulary.empty() ||
		candidates.max_pitch_candidates == 0 ||
		candidates.max_event_candidates == 0 ||
		(candidates.include_rests &&
			candidates.max_event_candidates < 2U)) {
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
		!detail::finite_unit_interval(infill.empty_boundary_score) ||
		!detail::finite_unit_interval(infill.rest_boundary_score) ||
		!std::isfinite(infill.boundary_interval_decay_semitones) ||
		infill.boundary_interval_decay_semitones <= 0.0 ||
		infill.preferred_boundary_interval_semitones > 127U ||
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
