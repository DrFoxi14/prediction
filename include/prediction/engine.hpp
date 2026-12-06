#pragma once

#include <cstdint>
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

	bool set_time_signature(
		std::uint16_t effective_measure_index,
		const TimeSignature& time_signature
	);

	bool set_harmonic_hint(
		const std::optional<HarmonicHint>& hint
	);

	bool set_key_signature_prior(
		const std::optional<KeySignaturePrior>& prior
	);

	void set_pickup_state(
		bool anacrusis,
		bool pickup_phase_unknown
	);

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
