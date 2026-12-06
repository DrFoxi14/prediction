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

	void set_time_signature(const TimeSignature& time_signature);
	void set_harmonic_hint(const std::optional<HarmonicHint>& hint);

	void observe(const NoteEvent& event);

	PredictionResult predict_next() const;

	GapPredictionResult predict_gap(
		const std::vector<NoteEvent>& left_context,
		const std::vector<NoteEvent>& right_context,
		Duration exact_budget,
		MetricPosition start_position
	) const;

	const MusicalContext& context() const noexcept;

private:
	EngineParameters parameters_;
	MusicalContext context_;
};

} // namespace prediction
