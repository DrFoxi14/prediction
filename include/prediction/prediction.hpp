#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "adaptation.hpp"
#include "event.hpp"

namespace prediction {

struct LayerRawScores {
	double micro = 0.0;
	double gravity = 0.0;
	double memory = 0.0;
};

struct LayerContributions {
	double micro = 0.0;
	double gravity = 0.0;
	double memory = 0.0;
};

struct CandidatePrediction {
	MusicalEvent event;

	double raw_score = 0.0;
	double confidence = 0.0;

	LayerRawScores raw_layers;
	LayerContributions contributions;

	std::vector<std::string> explanations;
};

struct ForecastCandidate {
	MusicalEvent event;
	double probability = 0.0;
};

struct LayerForecast {
	// Full bounded candidate distribution, normalized to sum to one.
	std::vector<ForecastCandidate> candidates;
};

struct LayerForecasts {
	LayerForecast micro;
	LayerForecast gravity;
	LayerForecast memory;
};

struct PredictionResult {
	std::uint64_t context_revision = 0;

	std::vector<CandidatePrediction> candidates;
	LayerForecasts layer_forecasts;

	EffectiveLayerWeights effective_weights;
	LayerSurprise last_surprise;
	bool has_last_surprise = false;

	double tension = 0.0;
	double tonal_uncertainty = 1.0;
};

} // namespace prediction
