#pragma once

#include <cstdint>
#include <vector>

#include "rhythm.hpp"

namespace prediction {

struct LayerWeights {
	double micro = 1.0;
	double gravity = 1.0;
	double memory = 1.0;
};

struct MicroParameters {
	double inertia_weight = 0.25;
	double step_weight = 0.25;
	double leap_recovery_weight = 0.30;
	double rhythmic_weight = 0.20;

	double step_decay = 0.25;
	std::int16_t leap_threshold_semitones = 5;
	double leap_growth_rate = 0.35;
	double return_step_decay = 1.0;
	double inertia_leap_attenuation = 0.70;
	double inertia_attenuation_rate = 0.25;
	double rhythmic_ratio_decay = 0.50;
};

struct GravityParameters {
	double tonal_center_weight = 0.35;
	double stability_weight = 0.30;
	double resolution_weight = 0.35;

	double tonal_memory_decay = 0.08;
	double tonal_temperature = 1.0;
	double harmonic_hint_weight = 0.50;

	double landing_base = 0.15;
	double landing_metric_weight = 0.55;
	double landing_duration_weight = 0.30;
	double neutral_stability = 0.50;
};

struct MemoryParameters {
	double exact_chromatic_weight = 0.20;
	double diatonic_step_weight = 0.25;
	double contour_weight = 0.15;
	double transposition_weight = 0.20;
	double rhythmic_pattern_weight = 0.20;

	unsigned min_motif_length = 3;
	unsigned max_motif_length = 8;
	unsigned max_stored_motifs = 128;
};

struct CandidateGeneratorParameters {
	std::int16_t midi_min = 36;
	std::int16_t midi_max = 96;
	std::uint8_t pitch_window_below = 12;
	std::uint8_t pitch_window_above = 12;

	std::vector<Rational> duration_vocabulary;
	bool include_rests = true;
	bool include_harmonic_tones = true;
	unsigned max_pitch_candidates = 128;
	unsigned max_event_candidates = 512;
};

struct InfillParameters {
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

	unsigned top_k = 5;
	bool debug_explanations = false;
};

} // namespace prediction
