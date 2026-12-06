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
	std::vector<MusicalEvent> candidates;
	CandidateGenerationDiagnostics diagnostics;
};

class CandidateGenerator {
public:
	explicit CandidateGenerator(
		const CandidateGeneratorParameters& parameters
	);

	CandidateGenerationResult generate_next(
		const MusicalContext& context,
		const Rational& next_onset
	) const;

private:
	CandidateGeneratorParameters parameters_;
};

} // namespace prediction
