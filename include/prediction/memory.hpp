#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <vector>

#include "event.hpp"

namespace prediction {

struct StructuralToken {
	EventType event_type = EventType::Note;

	bool has_chromatic_interval = false;
	std::int16_t chromatic_interval = 0;

	std::int8_t contour = 0;
	Rational duration_ratio{1, 1};
};

struct StructuralTokenLess {
	bool operator()(
		const StructuralToken& left,
		const StructuralToken& right
	) const noexcept {
		if (left.event_type != right.event_type) {
			return static_cast<std::uint8_t>(left.event_type) <
				static_cast<std::uint8_t>(right.event_type);
		}

		if (left.has_chromatic_interval !=
			right.has_chromatic_interval) {
			return !left.has_chromatic_interval;
		}

		if (left.chromatic_interval != right.chromatic_interval) {
			return left.chromatic_interval <
				right.chromatic_interval;
		}

		if (left.contour != right.contour) {
			return left.contour < right.contour;
		}

		int comparison = 0;
		if (rational_compare(
			left.duration_ratio,
			right.duration_ratio,
			comparison
		)) {
			return comparison < 0;
		}

		if (left.duration_ratio.den != right.duration_ratio.den) {
			return left.duration_ratio.den <
				right.duration_ratio.den;
		}

		return left.duration_ratio.num < right.duration_ratio.num;
	}
};

struct SuffixNode {
	std::map<StructuralToken, std::uint32_t, StructuralTokenLess> edges;
	std::vector<std::uint64_t> occurrence_indices;
};

struct MultiOrderSuffixMatcher {
	std::vector<SuffixNode> nodes =
		std::vector<SuffixNode>(std::size_t{1});
	std::uint32_t indexed_event_count = 0;
};

struct StructuralMemory {
	MultiOrderSuffixMatcher suffix_index;
};

inline bool is_valid_structural_token(
	const StructuralToken& token
) noexcept {
	const bool valid_event_type =
		token.event_type == EventType::Note ||
		token.event_type == EventType::Rest;

	if (!valid_event_type ||
		token.contour < -1 ||
		token.contour > 1 ||
		!is_positive_rational(token.duration_ratio) ||
		(!token.has_chromatic_interval &&
			token.chromatic_interval != 0)) {
		return false;
	}

	if (token.event_type == EventType::Rest) {
		return !token.has_chromatic_interval &&
			token.chromatic_interval == 0 &&
			token.contour == 0;
	}

	return true;
}

} // namespace prediction
