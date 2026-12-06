#pragma once

#include <vector>

#include "prediction.hpp"

namespace prediction {

struct GapCandidatePrediction {
	// Complete sequence; not a single isolated note.
	std::vector<NoteEvent> events;

	double raw_score = 0.0;
	double confidence = 0.0;

	// Duration-weighted averages over the exact Gap budget.
	LayerRawScores raw_layers;
	LayerBreakdown contributions;

	Duration total_duration;
	double left_boundary_score = 0.0;
	double right_boundary_score = 0.0;
	double boundary_contribution = 0.0;

	bool is_valid = true;
};

struct GapPredictionResult {
	std::vector<GapCandidatePrediction> candidates;
	bool exact_budget_satisfied = false;
	bool search_truncated = false;
};

} // namespace prediction
