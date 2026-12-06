#pragma once

#include <cstdint>
#include <limits>
#include <vector>

namespace prediction {

struct Rational {
	std::int64_t num = 0;
	std::int64_t den = 1;
};

constexpr std::uint64_t unsigned_magnitude(
	std::int64_t value
) noexcept {
	return value < 0
		? static_cast<std::uint64_t>(
			0ULL - static_cast<std::uint64_t>(value)
		)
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

constexpr bool is_canonical_rational(
	const Rational& value
) noexcept {
	if (value.den <= 0) {
		return false;
	}

	if (value.num == 0) {
		return value.den == 1;
	}

	return greatest_common_divisor(
		unsigned_magnitude(value.num),
		static_cast<std::uint64_t>(value.den)
	) == 1;
}

constexpr bool is_positive_rational(
	const Rational& value
) noexcept {
	return is_canonical_rational(value) && value.num > 0;
}

constexpr bool checked_add_int64(
	std::int64_t left,
	std::int64_t right,
	std::int64_t& result
) noexcept {
	constexpr std::int64_t minimum =
		std::numeric_limits<std::int64_t>::min();
	constexpr std::int64_t maximum =
		std::numeric_limits<std::int64_t>::max();

	if ((right > 0 && left > maximum - right) ||
		(right < 0 && left < minimum - right)) {
		return false;
	}

	result = left + right;
	return true;
}

constexpr bool checked_subtract_int64(
	std::int64_t left,
	std::int64_t right,
	std::int64_t& result
) noexcept {
	constexpr std::int64_t minimum =
		std::numeric_limits<std::int64_t>::min();
	constexpr std::int64_t maximum =
		std::numeric_limits<std::int64_t>::max();

	if ((right > 0 && left < minimum + right) ||
		(right < 0 && left > maximum + right)) {
		return false;
	}

	result = left - right;
	return true;
}

constexpr bool checked_multiply_int64(
	std::int64_t left,
	std::int64_t right,
	std::int64_t& result
) noexcept {
	constexpr std::int64_t minimum =
		std::numeric_limits<std::int64_t>::min();
	constexpr std::int64_t maximum =
		std::numeric_limits<std::int64_t>::max();

	if (left == 0 || right == 0) {
		result = 0;
		return true;
	}

	if (left == -1) {
		if (right == minimum) {
			return false;
		}
		result = -right;
		return true;
	}

	if (right == -1) {
		if (left == minimum) {
			return false;
		}
		result = -left;
		return true;
	}

	if (left > 0) {
		if ((right > 0 && left > maximum / right) ||
			(right < 0 && right < minimum / left)) {
			return false;
		}
	} else {
		if ((right > 0 && left < minimum / right) ||
			(right < 0 && left < maximum / right)) {
			return false;
		}
	}

	result = left * right;
	return true;
}

constexpr bool make_rational(
	std::int64_t numerator,
	std::int64_t denominator,
	Rational& result
) noexcept {
	if (denominator == 0) {
		return false;
	}

	if (denominator < 0) {
		if (denominator == std::numeric_limits<std::int64_t>::min() ||
			numerator == std::numeric_limits<std::int64_t>::min()) {
			return false;
		}
		numerator = -numerator;
		denominator = -denominator;
	}

	const std::uint64_t divisor = greatest_common_divisor(
		unsigned_magnitude(numerator),
		static_cast<std::uint64_t>(denominator)
	);

	if (divisor == 0) {
		return false;
	}

	const std::int64_t signed_divisor =
		static_cast<std::int64_t>(divisor);

	result.num = numerator / signed_divisor;
	result.den = denominator / signed_divisor;
	return true;
}

constexpr bool checked_add(
	const Rational& left,
	const Rational& right,
	Rational& result
) noexcept {
	if (!is_canonical_rational(left) ||
		!is_canonical_rational(right)) {
		return false;
	}

	const std::uint64_t common = greatest_common_divisor(
		static_cast<std::uint64_t>(left.den),
		static_cast<std::uint64_t>(right.den)
	);

	const std::int64_t left_factor =
		right.den / static_cast<std::int64_t>(common);
	const std::int64_t right_factor =
		left.den / static_cast<std::int64_t>(common);

	std::int64_t left_scaled = 0;
	std::int64_t right_scaled = 0;
	std::int64_t numerator = 0;
	std::int64_t denominator = 0;

	if (!checked_multiply_int64(left.num, left_factor, left_scaled) ||
		!checked_multiply_int64(right.num, right_factor, right_scaled) ||
		!checked_add_int64(left_scaled, right_scaled, numerator) ||
		!checked_multiply_int64(left.den, left_factor, denominator)) {
		return false;
	}

	return make_rational(numerator, denominator, result);
}

constexpr bool checked_subtract(
	const Rational& left,
	const Rational& right,
	Rational& result
) noexcept {
	if (!is_canonical_rational(left) ||
		!is_canonical_rational(right)) {
		return false;
	}

	const std::uint64_t common = greatest_common_divisor(
		static_cast<std::uint64_t>(left.den),
		static_cast<std::uint64_t>(right.den)
	);

	const std::int64_t left_factor =
		right.den / static_cast<std::int64_t>(common);
	const std::int64_t right_factor =
		left.den / static_cast<std::int64_t>(common);

	std::int64_t left_scaled = 0;
	std::int64_t right_scaled = 0;
	std::int64_t numerator = 0;
	std::int64_t denominator = 0;

	if (!checked_multiply_int64(left.num, left_factor, left_scaled) ||
		!checked_multiply_int64(right.num, right_factor, right_scaled) ||
		!checked_subtract_int64(left_scaled, right_scaled, numerator) ||
		!checked_multiply_int64(left.den, left_factor, denominator)) {
		return false;
	}

	return make_rational(numerator, denominator, result);
}

// Exact comparison using continued fractions; no cross-product overflow.
constexpr int compare_unsigned_fractions(
	std::uint64_t left_num,
	std::uint64_t left_den,
	std::uint64_t right_num,
	std::uint64_t right_den
) noexcept {
	bool inverted = false;

	while (true) {
		const std::uint64_t left_quotient = left_num / left_den;
		const std::uint64_t right_quotient = right_num / right_den;

		if (left_quotient != right_quotient) {
			const int comparison =
				left_quotient < right_quotient ? -1 : 1;
			return inverted ? -comparison : comparison;
		}

		const std::uint64_t left_remainder = left_num % left_den;
		const std::uint64_t right_remainder = right_num % right_den;

		if (left_remainder == 0 || right_remainder == 0) {
			if (left_remainder == 0 && right_remainder == 0) {
				return 0;
			}

			const int comparison =
				left_remainder == 0 ? -1 : 1;
			return inverted ? -comparison : comparison;
		}

		left_num = left_den;
		left_den = left_remainder;
		right_num = right_den;
		right_den = right_remainder;
		inverted = !inverted;
	}
}

constexpr bool rational_compare(
	const Rational& left,
	const Rational& right,
	int& result
) noexcept {
	if (left.den <= 0 || right.den <= 0) {
		return false;
	}

	const bool left_negative = left.num < 0;
	const bool right_negative = right.num < 0;

	if (left_negative != right_negative) {
		result = left_negative ? -1 : 1;
		return true;
	}

	const int magnitude_comparison = compare_unsigned_fractions(
		unsigned_magnitude(left.num),
		static_cast<std::uint64_t>(left.den),
		unsigned_magnitude(right.num),
		static_cast<std::uint64_t>(right.den)
	);

	result = left_negative
		? -magnitude_comparison
		: magnitude_comparison;
	return true;
}

constexpr bool rational_equal(
	const Rational& left,
	const Rational& right
) noexcept {
	int comparison = 0;
	return rational_compare(left, right, comparison) &&
		comparison == 0;
}

constexpr bool rational_less(
	const Rational& left,
	const Rational& right
) noexcept {
	int comparison = 0;
	return rational_compare(left, right, comparison) &&
		comparison < 0;
}

constexpr bool rational_less_equal(
	const Rational& left,
	const Rational& right
) noexcept {
	int comparison = 0;
	return rational_compare(left, right, comparison) &&
		comparison <= 0;
}

constexpr double rational_to_double(const Rational& value) noexcept {
	return static_cast<double>(value.num) /
		static_cast<double>(value.den);
}

struct TimeSignature {
	std::uint8_t numerator = 4;
	std::uint8_t denominator = 4;

	// Group sizes are measured in denominator-note units.
	// Empty grouping requests explicit inference by infer_pulse_grouping().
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

	const unsigned int denominator =
		static_cast<unsigned int>(time_signature.denominator);

	if ((denominator & (denominator - 1U)) != 0U) {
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
		total += static_cast<unsigned int>(group);
	}

	return total == static_cast<unsigned int>(
		time_signature.numerator
	);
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

	Rational measure_length;
	if (!make_rational(
		static_cast<std::int64_t>(time_signature.numerator),
		static_cast<std::int64_t>(time_signature.denominator),
		measure_length
	)) {
		return false;
	}

	return rational_less(position.offset, measure_length);
}

inline bool is_valid_duration(const Duration& duration) noexcept {
	return is_positive_rational(duration.value);
}

// Returns false if the meter is invalid or no documented grouping can be inferred.
bool infer_pulse_grouping(
	const TimeSignature& time_signature,
	std::vector<std::uint8_t>& grouping
);

// Returns false when metric accent is undefined for the supplied meter/position.
bool metric_accent(
	const MetricPosition& position,
	const TimeSignature& time_signature,
	double& accent
) noexcept;

} // namespace prediction
