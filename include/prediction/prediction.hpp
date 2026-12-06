#pragma once

#include <string>
#include <vector>

#include "event.hpp"

namespace prediction {

struct LayerRawScores {
	double micro = 0.0;
	double gravity = 0.0;
	double memory = 0.0;
};

struct LayerBreakdown {
	// Weighted contributions to the final score.
	double micro = 0.0;
	double gravity = 0.0;
	double memory = 0.0;
};

struct CandidatePrediction {
	NoteEvent event;

	double raw_score = 0.0;
	double confidence = 0.0;

	LayerRawScores raw_layers;
	LayerBreakdown contributions;

	// Populated only when EngineParameters::debug_explanations is true.
	std::vector<std::string> explanations;

	bool is_valid = true;
};

struct PredictionResult {
	std::vector<CandidatePrediction> candidates;
	double tension = 0.0;
	double tonal_uncertainty = 1.0;
};

} // namespace prediction
