#include <cassert>
#include <cmath>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <vector>

#include "prediction/engine.hpp"
#include "prediction/rhythm.hpp"

using namespace prediction;

namespace {

double probability_sum(const LayerForecast& forecast) {
	double sum = 0.0;
	for (const ForecastCandidate& candidate : forecast.candidates) {
		assert(is_valid_event(candidate.event));
		assert(std::isfinite(candidate.probability));
		assert(candidate.probability >= 0.0);
		assert(candidate.probability <= 1.0);
		sum += candidate.probability;
	}
	return sum;
}

bool within_adaptation_bounds(
	const EffectiveLayerWeights& weights,
	const AdaptationParameters& parameters
) {
	const double sum =
		weights.micro + weights.gravity + weights.memory;
	return weights.micro >= parameters.effective_weight_min &&
		weights.gravity >= parameters.effective_weight_min &&
		weights.memory >= parameters.effective_weight_min &&
		weights.micro <= parameters.effective_weight_max &&
		weights.gravity <= parameters.effective_weight_max &&
		weights.memory <= parameters.effective_weight_max &&
		std::abs(sum - 1.0) < 1.0e-8;
}

} // namespace

int main() {
	EngineParameters parameters;
	parameters.top_k = 4U;
	parameters.debug_explanations = true;
	parameters.infill.max_candidates_per_step = 512U;

	PredictionEngine engine(parameters);
	assert(engine.context().history.empty());
	assert(std::abs(
		engine.context().effective_weights.micro +
		engine.context().effective_weights.gravity +
		engine.context().effective_weights.memory -
		1.0
	) < 1.0e-10);

	assert(engine.set_meter_hint(
		std::optional<MeterHint>{MeterHint{4U, 4U, {2U, 2U}}}
	));

	const MusicalEvent first_note{
		EventType::Note,
		std::optional<std::int16_t>{60},
		Rational{0, 1},
		Rational{1, 1},
		90U
	};
	assert(engine.observe(first_note));
	assert(engine.context().revision == 2U);
	assert(is_valid_tonal_state(engine.context().tonal_state));

	const std::uint64_t revision_before_prediction =
		engine.context().revision;
	const PredictionResult forecast = engine.predict_next();
	const PredictionResult repeated_forecast = engine.predict_next();

	assert(engine.context().revision == revision_before_prediction);
	assert(forecast.context_revision == revision_before_prediction);
	assert(!forecast.candidates.empty());
	assert(forecast.candidates.size() <= parameters.top_k);
	assert(forecast.candidates.front().raw_score >=
		forecast.candidates.back().raw_score);
	assert(!forecast.layer_forecasts.micro.candidates.empty());
	assert(!forecast.layer_forecasts.gravity.candidates.empty());
	assert(!forecast.layer_forecasts.memory.candidates.empty());

	assert(std::abs(
		probability_sum(forecast.layer_forecasts.micro) - 1.0
	) < 1.0e-8);
	assert(std::abs(
		probability_sum(forecast.layer_forecasts.gravity) - 1.0
	) < 1.0e-8);
	assert(std::abs(
		probability_sum(forecast.layer_forecasts.memory) - 1.0
	) < 1.0e-8);

	assert(forecast.candidates.size() ==
		repeated_forecast.candidates.size());
	for (std::size_t index = 0;
		index < forecast.candidates.size();
		++index) {
		assert(same_predicted_event(
			forecast.candidates[index].event,
			repeated_forecast.candidates[index].event
		));
		assert(std::abs(
			forecast.candidates[index].raw_score -
			repeated_forecast.candidates[index].raw_score
		) < 1.0e-12);
	}

	MusicalEvent actual = forecast.candidates.front().event;
	actual.velocity = static_cast<std::uint8_t>(
		actual.type == EventType::Note ? 73U : 0U
	);
	assert(engine.observe(actual, forecast));
	assert(engine.context().revision == revision_before_prediction + 1U);
	assert(engine.context().has_last_surprise);
	assert(engine.context().last_surprise.micro >= 0.0);
	assert(engine.context().last_surprise.micro <= 1.0);
	assert(engine.context().last_surprise.gravity >= 0.0);
	assert(engine.context().last_surprise.gravity <= 1.0);
	assert(engine.context().last_surprise.memory >= 0.0);
	assert(engine.context().last_surprise.memory <= 1.0);
	assert(within_adaptation_bounds(
		engine.context().effective_weights,
		parameters.adaptation
	));

	// A receipt is single-use: its revision no longer matches the context.
	assert(!engine.observe(actual, forecast));

	const PredictionResult stale_after_hint = engine.predict_next();
	const HarmonicHint hint{
		std::vector<std::int16_t>{60, 64, 67},
		std::optional<std::int16_t>{36},
		0.75
	};
	assert(engine.set_harmonic_hint(
		std::optional<HarmonicHint>{hint}
	));
	assert(!engine.observe(actual, stale_after_hint));
	assert(engine.context().harmonic_hint.has_value());

	const MusicalEvent left_note{
		EventType::Note,
		std::optional<std::int16_t>{60},
		Rational{0, 1},
		Rational{1, 2},
		90U
	};
	const MusicalEvent right_note{
		EventType::Note,
		std::optional<std::int16_t>{62},
		Rational{1, 1},
		Rational{1, 2},
		90U
	};
	const GapPredictionResult gap = engine.predict_gap(
		std::vector<MusicalEvent>{left_note},
		std::vector<MusicalEvent>{right_note},
		Rational{1, 2},
		Rational{1, 2}
	);
	assert(gap.exact_budget_satisfied);
	assert(!gap.candidates.empty());
	assert(gap.candidates.size() <= parameters.top_k);
	double confidence_sum = 0.0;
	for (const GapCandidatePrediction& candidate : gap.candidates) {
		assert(!candidate.events.empty());
		assert(rational_equal(
			candidate.total_duration,
			Rational{1, 2}
		));
		Rational total{0, 1};
		for (const MusicalEvent& event : candidate.events) {
			assert(is_valid_event(event));
			assert(checked_add(total, event.duration, total));
		}
		assert(rational_equal(total, Rational{1, 2}));
		assert(candidate.left_boundary_score >= 0.0);
		assert(candidate.left_boundary_score <= 1.0);
		assert(candidate.right_boundary_score >= 0.0);
		assert(candidate.right_boundary_score <= 1.0);
		assert(candidate.confidence >= 0.0);
		assert(candidate.confidence <= 1.0);
		confidence_sum += candidate.confidence;
	}
	assert(std::abs(confidence_sum - 1.0) < 1.0e-8);

	const GapPredictionResult invalid_gap = engine.predict_gap(
		std::vector<MusicalEvent>{left_note},
		std::vector<MusicalEvent>{right_note},
		Rational{0, 1},
		Rational{1, 2}
	);
	assert(!invalid_gap.exact_budget_satisfied);
	assert(invalid_gap.candidates.empty());

	double accent = 0.0;
	assert(metric_accent(
		Rational{0, 1},
		MeterHint{4U, 4U, {2U, 2U}},
		accent
	));
	assert(std::abs(accent - 1.0) < 1.0e-12);
	assert(metric_accent(
		Rational{2, 1},
		MeterHint{4U, 4U, {2U, 2U}},
		accent
	));
	assert(std::abs(accent - 0.80) < 1.0e-12);

	std::vector<std::uint8_t> inferred_grouping;
	assert(infer_pulse_grouping(
		MeterHint{6U, 8U, {}},
		inferred_grouping
	));
	assert(inferred_grouping == std::vector<std::uint8_t>({3U, 3U}));

	EngineParameters invalid_parameters = parameters;
	invalid_parameters.adaptation.effective_weight_min = 0.4;
	invalid_parameters.adaptation.effective_weight_max = 0.5;
	bool constructor_rejected_invalid_parameters = false;
	try {
		PredictionEngine invalid_engine(invalid_parameters);
		(void)invalid_engine;
	} catch (const std::invalid_argument&) {
		constructor_rejected_invalid_parameters = true;
	}
	assert(constructor_rejected_invalid_parameters);

	engine.reset();
	assert(engine.context().history.empty());
	assert(!engine.context().has_last_surprise);
	assert(within_adaptation_bounds(
		engine.context().effective_weights,
		parameters.adaptation
	));

	return 0;
}
