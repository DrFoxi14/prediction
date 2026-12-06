#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <limits>
#include <vector>

#include "prediction/candidate_generator.hpp"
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
	assert(engine.context().revision == 3U);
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

	PredictionResult misaligned_forecast = forecast;
	misaligned_forecast.layer_forecasts.memory.candidates.front()
		.event.duration = Rational{3, 2};
	assert(!engine.observe(actual, misaligned_forecast));
	PredictionResult empty_layer_forecast = forecast;
	empty_layer_forecast.layer_forecasts.gravity.candidates.clear();
	assert(!engine.observe(actual, empty_layer_forecast));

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

	// A constrained candidate cap must still leave room for a Rest.
	CandidateGeneratorParameters constrained_candidates =
		parameters.candidates;
	constrained_candidates.max_event_candidates = 4U;
	constrained_candidates.max_pitch_candidates = 4U;
	CandidateGenerator constrained_generator(constrained_candidates);
	MusicalContext generation_context;
	generation_context.history.push_back(first_note);
	const CandidateGenerationResult constrained_result =
		constrained_generator.generate_next(
			generation_context,
			Rational{1, 1}
		);
	assert(constrained_result.candidates.size() == 4U);
	bool contains_rest = false;
	bool contains_center_note = false;
	for (const MusicalEvent& event : constrained_result.candidates) {
		contains_rest = contains_rest || event.type == EventType::Rest;
		contains_center_note = contains_center_note ||
			(event.type == EventType::Note &&
				event.midi_pitch.has_value() &&
				*event.midi_pitch == 60);
	}
	assert(contains_rest);
	assert(contains_center_note);

	// Without sounding history, the fallback pitch anchors the finite range.
	CandidateGeneratorParameters fallback_parameters =
		parameters.candidates;
	fallback_parameters.midi_min = 40;
	fallback_parameters.midi_max = 90;
	fallback_parameters.fallback_pitch = 72;
	fallback_parameters.pitch_window_below = 2U;
	fallback_parameters.pitch_window_above = 3U;
	fallback_parameters.max_pitch_candidates = 6U;
	fallback_parameters.max_event_candidates = 48U;
	fallback_parameters.include_rests = false;
	fallback_parameters.default_note_velocity = 105U;
	CandidateGenerator fallback_generator(fallback_parameters);
	const CandidateGenerationResult fallback_result =
		fallback_generator.generate_next(
			MusicalContext{},
			Rational{0, 1}
		);
	std::vector<std::int16_t> fallback_pitches;
	for (const MusicalEvent& event : fallback_result.candidates) {
		assert(event.type == EventType::Note);
		assert(event.velocity == 105U);
		if (std::find(
			fallback_pitches.begin(),
			fallback_pitches.end(),
			*event.midi_pitch
		) == fallback_pitches.end()) {
			fallback_pitches.push_back(*event.midi_pitch);
		}
	}
	assert(fallback_pitches.size() == 6U);
	assert(std::find(
		fallback_pitches.begin(),
		fallback_pitches.end(),
		72
	) != fallback_pitches.end());
	for (const std::int16_t pitch : fallback_pitches) {
		assert(pitch >= 70 && pitch <= 75);
	}

	// Chord tones retain priority when the pitch-candidate cap is tight.
	CandidateGeneratorParameters harmonic_parameters =
		parameters.candidates;
	harmonic_parameters.max_pitch_candidates = 3U;
	harmonic_parameters.max_event_candidates = 24U;
	harmonic_parameters.include_rests = false;
	CandidateGenerator harmonic_generator(harmonic_parameters);
	MusicalContext harmonic_context;
	harmonic_context.history.push_back(MusicalEvent{
		EventType::Note,
		std::optional<std::int16_t>{72},
		Rational{0, 1},
		Rational{1, 1},
		90U
	});
	harmonic_context.harmonic_hint = HarmonicHint{
		std::vector<std::int16_t>{60, 64, 67},
		std::nullopt,
		1.0
	};
	const CandidateGenerationResult harmonic_result =
		harmonic_generator.generate_next(
			harmonic_context,
			Rational{1, 1}
		);
	std::vector<std::int16_t> harmonic_pitches;
	for (const MusicalEvent& event : harmonic_result.candidates) {
		if (std::find(
			harmonic_pitches.begin(),
			harmonic_pitches.end(),
			*event.midi_pitch
		) == harmonic_pitches.end()) {
			harmonic_pitches.push_back(*event.midi_pitch);
		}
	}
	assert(harmonic_pitches.size() == 3U);
	assert(std::find(
		harmonic_pitches.begin(),
		harmonic_pitches.end(),
		72
	) != harmonic_pitches.end());
	assert(std::find(
		harmonic_pitches.begin(),
		harmonic_pitches.end(),
		60
	) != harmonic_pitches.end());
	assert(std::find(
		harmonic_pitches.begin(),
		harmonic_pitches.end(),
		64
	) != harmonic_pitches.end());

	// Invalid event endpoints are filtered by candidate generation.
	CandidateGeneratorParameters endpoint_parameters =
		parameters.candidates;
	endpoint_parameters.include_rests = false;
	CandidateGenerator endpoint_generator(endpoint_parameters);
	MusicalContext endpoint_context;
	const std::int64_t max_time =
		std::numeric_limits<std::int64_t>::max();
	const MusicalEvent last_representable_event{
		EventType::Note,
		std::optional<std::int16_t>{60},
		Rational{max_time - 1, 1},
		Rational{1, 1},
		90U
	};
	assert(is_valid_event(last_representable_event));
	endpoint_context.history.push_back(last_representable_event);
	const CandidateGenerationResult endpoint_result =
		endpoint_generator.generate_next(
			endpoint_context,
			Rational{max_time, 1}
		);
	assert(endpoint_result.candidates.empty());

	// Rest-only input exercises structural suffix lookup without a tonal key.
	PredictionEngine rest_engine(parameters);
	const MusicalEvent first_rest{
		EventType::Rest,
		std::nullopt,
		Rational{0, 1},
		Rational{1, 1},
		0U
	};
	assert(rest_engine.observe(first_rest));
	const PredictionResult rest_forecast_one =
		rest_engine.predict_next();
	const MusicalEvent second_rest{
		EventType::Rest,
		std::nullopt,
		Rational{1, 1},
		Rational{1, 1},
		0U
	};
	assert(rest_engine.observe(second_rest, rest_forecast_one));
	const PredictionResult rest_forecast_two =
		rest_engine.predict_next();
	const MusicalEvent third_rest{
		EventType::Rest,
		std::nullopt,
		Rational{2, 1},
		Rational{1, 1},
		0U
	};
	assert(rest_engine.observe(third_rest, rest_forecast_two));
	const PredictionResult rest_forecast_three =
		rest_engine.predict_next();
	const MusicalEvent fourth_rest{
		EventType::Rest,
		std::nullopt,
		Rational{3, 1},
		Rational{1, 1},
		0U
	};
	assert(rest_engine.observe(fourth_rest, rest_forecast_three));
	assert(rest_engine.context().structural_memory
		.suffix_index.indexed_event_count == 4U);
	assert(rest_engine.context().structural_memory
		.suffix_index.nodes.size() > 1U);
	const PredictionResult rest_suffix_forecast =
		rest_engine.predict_next();
	assert(!rest_suffix_forecast.layer_forecasts.memory
		.candidates.empty());

	PredictionEngine compound_meter_engine(parameters);
	assert(compound_meter_engine.set_meter_hint(
		std::optional<MeterHint>{MeterHint{6U, 8U, {3U, 3U}}}
	));
	assert(compound_meter_engine.observe(first_note));
	assert(compound_meter_engine.context().tonal_state
		.pulse_state.beat_period.has_value());
	assert(rational_equal(
		*compound_meter_engine.context().tonal_state
			.pulse_state.beat_period,
		Rational{3, 2}
	));

	EngineParameters invalid_pulse_parameters = parameters;
	invalid_pulse_parameters.gravity.pulse.minimum_ioi_match_tolerance =
		0.0;
	bool invalid_pulse_rejected = false;
	try {
		PredictionEngine invalid_pulse_engine(
			invalid_pulse_parameters
		);
		(void)invalid_pulse_engine;
	} catch (const std::invalid_argument&) {
		invalid_pulse_rejected = true;
	}
	assert(invalid_pulse_rejected);

	EngineParameters invalid_metric_parameters = parameters;
	invalid_metric_parameters.gravity.metric_accent.group_start = 1.5;
	bool invalid_metric_rejected = false;
	try {
		PredictionEngine invalid_metric_engine(
			invalid_metric_parameters
		);
		(void)invalid_metric_engine;
	} catch (const std::invalid_argument&) {
		invalid_metric_rejected = true;
	}
	assert(invalid_metric_rejected);

	const PredictionResult before_reset = engine.predict_next();
	const std::uint64_t revision_before_reset =
		engine.context().revision;
	engine.reset();
	assert(engine.context().revision == revision_before_reset + 1U);
	assert(engine.context().history.empty());
	assert(engine.observe(first_note));
	assert(!engine.observe(actual, before_reset));
	assert(!engine.context().has_last_surprise);
	assert(within_adaptation_bounds(
		engine.context().effective_weights,
		parameters.adaptation
	));

	return 0;
}
