#pragma once

#include <cstdint>
#include <vector>

#include "context.hpp"
#include "parameters.hpp"

namespace prediction {

struct CandidateGenerationDiagnostics {
	unsigned pitch_candidates = 0;
	unsigned event_candidates = 0;
	unsigned rejected_out_of_range = 0;
	unsigned rejected_by_constraints = 0;
	bool candidate_limit_reached = false;
};

struct CandidateGenerationResult {
	std::vector<NoteEvent> candidates;
	CandidateGenerationDiagnostics diagnostics;
};

class CandidateGenerator {
public:
	explicit CandidateGenerator(
		const CandidateGeneratorParameters& parameters
	);

	CandidateGenerationResult generate_next(
		const MusicalContext& context,
		const MetricPosition& next_position
	) const;

	// Uses context.tonal_state.dominant_hypothesis for deterministic spelling.
	SpelledPitch spell_pitch(
		std::int16_t midi,
		const MusicalContext& context,
		std::int8_t melodic_direction
	) const;

private:
	CandidateGeneratorParameters parameters_;
};

} // namespace prediction
