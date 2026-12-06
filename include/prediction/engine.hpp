#pragma once

#include <optional>
#include <vector>

#include "context.hpp"
#include "infill.hpp"
#include "parameters.hpp"
#include "prediction.hpp"

namespace prediction {

class PredictionEngine {
public:
	explicit PredictionEngine(const EngineParameters& parameters);

	void reset();

	bool set_meter_hint(const std::optional<MeterHint>& hint);
	bool set_harmonic_hint(const std::optional<HarmonicHint>& hint);

	// Bootstrap only: valid while the event history is empty.
	bool observe(const MusicalEvent& event);

	// Normal online path: evaluates the prior forecast, adapts, then observes.
	bool observe(
		const MusicalEvent& actual_event,
		const PredictionResult& previous_prediction
	);

	// Read-only: does not modify context or adaptation state.
	PredictionResult predict_next() const;

	GapPredictionResult predict_gap(
		const std::vector<MusicalEvent>& left_context,
		const std::vector<MusicalEvent>& right_context,
		Rational exact_budget,
		Rational gap_onset
	) const;

	const MusicalContext& context() const noexcept;

private:
	EngineParameters parameters_;
	MusicalContext context_;
};

} // namespace prediction
