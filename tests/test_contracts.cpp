#include <cassert>
#include <cstdint>
#include <limits>
#include <optional>
#include <type_traits>
#include <utility>
#include <vector>

#include "prediction/adaptation.hpp"
#include "prediction/candidate_generator.hpp"
#include "prediction/context.hpp"
#include "prediction/engine.hpp"
#include "prediction/event.hpp"
#include "prediction/infill.hpp"
#include "prediction/memory.hpp"
#include "prediction/parameters.hpp"
#include "prediction/pitch.hpp"
#include "prediction/prediction.hpp"
#include "prediction/rhythm.hpp"
#include "prediction/tonality.hpp"

using namespace prediction;

static_assert(std::is_same_v<
	decltype(std::declval<const PredictionEngine&>().predict_next()),
	PredictionResult
>);

static_assert(std::is_same_v<
	decltype(std::declval<const PredictionEngine&>().predict_gap(
		std::declval<const std::vector<MusicalEvent>&>(),
		std::declval<const std::vector<MusicalEvent>&>(),
		std::declval<Rational>(),
		std::declval<Rational>()
	)),
	GapPredictionResult
>);

static_assert(std::is_same_v<
	decltype(std::declval<PredictionEngine&>().observe(
		std::declval<const MusicalEvent&>(),
		std::declval<const PredictionResult&>()
	)),
	bool
>);

int main() {
	const std::int64_t minimum =
		std::numeric_limits<std::int64_t>::min();
	const std::int64_t maximum =
		std::numeric_limits<std::int64_t>::max();

	assert(unsigned_magnitude(minimum) ==
		(std::uint64_t{1} << 63U));
	assert(unsigned_magnitude(-1) == 1U);
	assert(unsigned_magnitude(0) == 0U);

	Rational normalized;
	assert(make_rational(-2, -4, normalized));
	assert(normalized.num == 1);
	assert(normalized.den == 2);
	assert(is_canonical_rational(normalized));

	Rational minimum_rational;
	assert(make_rational(minimum, 1, minimum_rational));
	assert(minimum_rational.num == minimum);
	assert(minimum_rational.den == 1);
	assert(is_canonical_rational(minimum_rational));

	Rational arithmetic_result;
	assert(!checked_add(
		Rational{maximum, 1},
		Rational{1, 1},
		arithmetic_result
	));
	assert(!checked_subtract(
		Rational{minimum, 1},
		Rational{1, 1},
		arithmetic_result
	));
	assert(!checked_multiply(
		Rational{maximum, 1},
		Rational{2, 1},
		arithmetic_result
	));

	assert(!rational_equal(
		Rational{1, -4},
		Rational{1, 4}
	));
	assert(!rational_less(
		Rational{1, 4},
		Rational{1, -4}
	));
	assert(rational_equal(
		Rational{2, 8},
		Rational{1, 4}
	));
	assert(rational_less(
		Rational{1, 8},
		Rational{1, 4}
	));

	const MusicalEvent note{
		EventType::Note,
		std::optional<std::int16_t>{60},
		Rational{0, 1},
		Rational{1, 1},
		90
	};

	// No MeterHint or HarmonicHint is required to validate a sound event.
	assert(is_valid_event(note));

	// An auditory event may continue for multiple beats without bar splitting.
	const MusicalEvent sustained_note{
		EventType::Note,
		std::optional<std::int16_t>{64},
		Rational{1, 2},
		Rational{10, 1},
		100
	};
	assert(is_valid_event(sustained_note));

	MetricAccentParameters invalid_accent_tolerance;
	invalid_accent_tolerance.boundary_tolerance = 0.75;
	assert(!is_valid_metric_accent_parameters(
		invalid_accent_tolerance
	));

	const MusicalEvent overflowing_event_end{
		EventType::Note,
		std::optional<std::int16_t>{60},
		Rational{maximum, 1},
		Rational{1, 1},
		90
	};
	assert(!is_valid_event(overflowing_event_end));

	const MusicalEvent invalid_low_pitch{
		EventType::Note,
		std::optional<std::int16_t>{-1},
		Rational{0, 1},
		Rational{1, 1},
		90
	};
	assert(!is_valid_event(invalid_low_pitch));

	const MusicalEvent invalid_high_pitch{
		EventType::Note,
		std::optional<std::int16_t>{128},
		Rational{0, 1},
		Rational{1, 1},
		90
	};
	assert(!is_valid_event(invalid_high_pitch));

	const MusicalEvent missing_note_pitch{
		EventType::Note,
		std::nullopt,
		Rational{0, 1},
		Rational{1, 1},
		90
	};
	assert(!is_valid_event(missing_note_pitch));

	const MusicalEvent invalid_note_velocity{
		EventType::Note,
		std::optional<std::int16_t>{60},
		Rational{0, 1},
		Rational{1, 1},
		200
	};
	assert(!is_valid_event(invalid_note_velocity));

	const MusicalEvent rest{
		EventType::Rest,
		std::nullopt,
		Rational{1, 1},
		Rational{1, 2},
		0
	};
	assert(is_valid_event(rest));

	const MusicalEvent invalid_rest{
		EventType::Rest,
		std::optional<std::int16_t>{60},
		Rational{1, 1},
		Rational{1, 2},
		0
	};
	assert(!is_valid_event(invalid_rest));

	const MusicalEvent invalid_negative_onset{
		EventType::Note,
		std::optional<std::int16_t>{60},
		Rational{-1, 1},
		Rational{1, 1},
		90
	};
	assert(!is_valid_event(invalid_negative_onset));

	assert(same_predicted_event(note, note));
	assert(!same_predicted_event(note, sustained_note));

	const MeterHint meter_hint{6, 8, {3, 3}};
	assert(is_valid_meter_hint(meter_hint));

	const HarmonicHint harmonic_hint{
		std::vector<std::int16_t>{60, 64, 67},
		std::optional<std::int16_t>{36},
		0.8
	};
	assert(is_valid_harmonic_hint(harmonic_hint));

	MusicalContext context;
	assert(context.history.empty());
	assert(!context.meter_hint.has_value());
	assert(!context.harmonic_hint.has_value());
	assert(is_valid_tonal_state(context.tonal_state));

	const KeyHypothesis c_ionian{0, Mode::Ionian};
	const KeyHypothesis a_aeolian{9, Mode::Aeolian};

	TonalState tonal_state;
	tonal_state.distribution = {
		{c_ionian, 0.60, 0.70},
		{a_aeolian, 0.40, 0.50}
	};
	tonal_state.dominant_hypothesis = c_ionian;
	tonal_state.entropy = 0.97;
	tonal_state.harmonic_function = HarmonicFunctionState{
		5,
		HarmonyRole::Dominant,
		0.85
	};
	tonal_state.tendency = TendencyState{
		true,
		std::optional<std::uint8_t>{0},
		std::optional<std::uint8_t>{1},
		0.80
	};
	tonal_state.pulse_state.beat_period = Rational{1, 1};
	tonal_state.pulse_state.phase = Rational{0, 1};
	tonal_state.pulse_state.confidence = 0.80;
	tonal_state.pulse_state.pulse_grouping = {2, 2};
	tonal_state.pulse_state.phrase_boundary_strength = 0.25;
	tonal_state.pulse_state.events_in_phrase = 4;
	tonal_state.pulse_state.phase_unknown = false;

	assert(is_valid_tonal_state(tonal_state));
	assert(is_valid_tendency_state(tonal_state.tendency));
	assert(KeyHypothesisLess{}(c_ionian, a_aeolian));

	TonalState invalid_tendency = tonal_state;
	invalid_tendency.tendency.strength = 1.5;
	assert(!is_valid_tonal_state(invalid_tendency));

	TonalState invalid_tonal_state = tonal_state;
	invalid_tonal_state.distribution[0].probability = 0.20;
	invalid_tonal_state.distribution[1].probability = 0.20;
	assert(!is_valid_tonal_state(invalid_tonal_state));

	TonalState missing_dominant = tonal_state;
	missing_dominant.dominant_hypothesis.reset();
	assert(!is_valid_tonal_state(missing_dominant));

	context.tonal_state = tonal_state;
	context.meter_hint = meter_hint;
	context.harmonic_hint = harmonic_hint;
	assert(context.meter_hint.has_value());
	assert(context.harmonic_hint.has_value());

	context.effective_weights = EffectiveLayerWeights{
		0.34,
		0.33,
		0.33
	};
	context.last_surprise = LayerSurprise{
		0.10,
		0.20,
		0.30,
		0.20
	};
	context.has_last_surprise = true;
	context.revision = 7;

	assert(context.has_last_surprise);
	assert(context.revision == 7);

	const StructuralToken token{
		EventType::Note,
		true,
		4,
		1,
		Rational{1, 2}
	};
	assert(is_valid_structural_token(token));

	const StructuralToken invalid_token{
		EventType::Note,
		false,
		3,
		0,
		Rational{1, 2}
	};
	assert(!is_valid_structural_token(invalid_token));

	const StructuralToken rest_token{
		EventType::Rest,
		false,
		0,
		0,
		Rational{1, 1}
	};
	assert(is_valid_structural_token(rest_token));

	const EngineParameters defaults;
	assert(!defaults.candidates.duration_vocabulary.empty());
	assert(is_valid_engine_parameters(defaults));

	EngineParameters invalid_parameters = defaults;
	invalid_parameters.candidates.duration_vocabulary.clear();
	assert(!is_valid_engine_parameters(invalid_parameters));

	EngineParameters invalid_rest_capacity = defaults;
	invalid_rest_capacity.candidates.max_event_candidates = 1U;
	assert(!is_valid_engine_parameters(invalid_rest_capacity));

	EngineParameters invalid_rest_fraction = defaults;
	invalid_rest_fraction.candidates.rest_candidate_fraction = 1.25;
	assert(!is_valid_engine_parameters(invalid_rest_fraction));

	EngineParameters invalid_adaptation_bounds = defaults;
	invalid_adaptation_bounds.adaptation.effective_weight_min = 0.40;
	invalid_adaptation_bounds.adaptation.effective_weight_max = 0.50;
	assert(!is_valid_engine_parameters(invalid_adaptation_bounds));

	PredictionResult forecast;
	forecast.context_revision = 7;
	forecast.effective_weights = EffectiveLayerWeights{
		0.34,
		0.33,
		0.33
	};
	forecast.layer_forecasts.micro.candidates.push_back(
		ForecastCandidate{note, 1.0}
	);
	forecast.layer_forecasts.gravity.candidates.push_back(
		ForecastCandidate{note, 1.0}
	);
	forecast.layer_forecasts.memory.candidates.push_back(
		ForecastCandidate{note, 1.0}
	);
	assert(forecast.context_revision == 7);

	GapCandidatePrediction gap_candidate;
	gap_candidate.events = {note, rest};
	gap_candidate.total_duration = Rational{3, 2};
	assert(gap_candidate.events.size() == 2);

	GapPredictionResult gap_result;
	gap_result.candidates.push_back(gap_candidate);
	assert(gap_result.candidates.front().events.size() == 2);
	assert(rational_equal(
		gap_result.candidates.front().total_duration,
		Rational{3, 2}
	));

	return 0;
}
