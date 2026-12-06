#pragma once

#include <cstdint>
#include <vector>

namespace prediction {

struct Rational {
	std::int32_t num = 0;
	std::int32_t den = 1;
};

constexpr std::uint64_t unsigned_magnitude(std::int64_t value) noexcept {
	return value < 0
		? static_cast<std::uint64_t>(-value)
		: static_cast<std::uint64_t>(value);
}

constexpr std::uint64_t greatest_common_divisor(
	std::uint64_t left,
	std::uint64_t right
) noexcept {
	while (right != 0) {
		const std::uint64_t remainder = left % right;
		left = right;
		right = remainder;
	}
	return left;
}

constexpr bool is_canonical_rational(const Rational& value) noexcept {
	if (value.den <= 0) {
		return false;
	}

	if (value.num == 0) {
		return value.den == 1;
	}

	return greatest_common_divisor(
		unsigned_magnitude(static_cast<std::int64_t>(value.num)),
		static_cast<std::uint64_t>(value.den)
	) == 1;
}

constexpr bool is_positive_rational(const Rational& value) noexcept {
	return is_canonical_rational(value) && value.num > 0;
}

constexpr bool rational_equal(
	const Rational& left,
	const Rational& right
) noexcept {
	return static_cast<std::int64_t>(left.num) * right.den ==
		static_cast<std::int64_t>(right.num) * left.den;
}

constexpr bool rational_less(
	const Rational& left,
	const Rational& right
) noexcept {
	return static_cast<std::int64_t>(left.num) * right.den <
		static_cast<std::int64_t>(right.num) * left.den;
}

struct TimeSignature {
	std::uint8_t numerator = 4;
	std::uint8_t denominator = 4;

	// Group sizes are measured in denominator-note units.
	// An empty grouping means that a documented default may be inferred.
	std::vector<std::uint8_t> pulse_grouping{2, 2};
};

struct MetricPosition {
	// Exact offset from measure start, expressed in whole-note units.
	Rational offset{0, 1};
	std::uint16_t measure_index = 0;
};

struct Duration {
	// Exact notated duration, expressed in whole-note units.
	Rational value{1, 4};
};

inline bool is_valid_time_signature(
	const TimeSignature& time_signature
) noexcept {
	if (time_signature.numerator == 0 ||
		time_signature.denominator == 0) {
		return false;
	}

	const std::uint8_t denominator = time_signature.denominator;
	const bool supported_denominator =
		denominator == 1 ||
		denominator == 2 ||
		denominator == 4 ||
		denominator == 8 ||
		denominator == 16 ||
		denominator == 32 ||
		denominator == 64;

	if (!supported_denominator) {
		return false;
	}

	if (time_signature.pulse_grouping.empty()) {
		return true;
	}

	unsigned int total = 0;
	for (const std::uint8_t group : time_signature.pulse_grouping) {
		if (group == 0) {
			return false;
		}
		total += group;
	}

	return total == time_signature.numerator;
}

inline bool is_valid_metric_position(
	const MetricPosition& position,
	const TimeSignature& time_signature
) noexcept {
	if (!is_valid_time_signature(time_signature) ||
		!is_canonical_rational(position.offset) ||
		position.offset.num < 0) {
		return false;
	}

	const std::int64_t offset_scaled =
		static_cast<std::int64_t>(position.offset.num) *
		time_signature.denominator;

	const std::int64_t measure_scaled =
		static_cast<std::int64_t>(time_signature.numerator) *
		position.offset.den;

	return offset_scaled < measure_scaled;
}

inline bool is_valid_duration(const Duration& duration) noexcept {
	return is_positive_rational(duration.value);
}

} // namespace prediction
