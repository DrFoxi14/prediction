#pragma once

#include <vector>

#include "prediction.hpp"

namespace prediction {

struct GapCandidatePrediction {
	// Complete event sequence filling the requested exact duration.
	std::vector<MusicalEvent> events;

	double raw_score = 0.0;
	double confidence = 0.0;

	// Duration-weighted averages across the complete sequence.
	LayerRawScores raw_layers;
	LayerContributions contributions;

	Rational total_duration{0, 1};
	double left_boundary_score = 0.0;
	double right_boundary_score = 0.0;
	double boundary_contribution = 0.0;
};

struct GapPredictionResult {
	std::vector<GapCandidatePrediction> candidates;
	bool exact_budget_satisfied = false;
	bool search_truncated = false;
};

} // namespace prediction
