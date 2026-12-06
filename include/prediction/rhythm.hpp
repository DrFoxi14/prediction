#pragma once

#include <cmath>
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
	} else if ((right > 0 && left < minimum / right) ||
		(right < 0 && left < maximum / right)) {
		return false;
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

constexpr bool checked_multiply(
	const Rational& left,
	const Rational& right,
	Rational& result
) noexcept {
	if (!is_canonical_rational(left) ||
		!is_canonical_rational(right)) {
		return false;
	}

	const std::uint64_t cross_left = greatest_common_divisor(
		unsigned_magnitude(left.num),
		static_cast<std::uint64_t>(right.den)
	);
	const std::uint64_t cross_right = greatest_common_divisor(
		unsigned_magnitude(right.num),
		static_cast<std::uint64_t>(left.den)
	);

	const std::int64_t left_num =
		left.num / static_cast<std::int64_t>(cross_left);
	const std::int64_t right_num =
		right.num / static_cast<std::int64_t>(cross_right);
	const std::int64_t left_den =
		left.den / static_cast<std::int64_t>(cross_right);
	const std::int64_t right_den =
		right.den / static_cast<std::int64_t>(cross_left);

	std::int64_t numerator = 0;
	std::int64_t denominator = 0;

	if (!checked_multiply_int64(left_num, right_num, numerator) ||
		!checked_multiply_int64(left_den, right_den, denominator)) {
		return false;
	}

	return make_rational(numerator, denominator, result);
}

// Exact comparison via continued fractions; no cross-product overflow.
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

inline bool rational_to_double(
	const Rational& value,
	double& result
) noexcept {
	if (!is_canonical_rational(value)) {
		return false;
	}

	result = static_cast<double>(value.num) /
		static_cast<double>(value.den);
	return std::isfinite(result);
}

struct MeterHint {
	std::uint8_t numerator = 4;
	std::uint8_t denominator = 4;

	// Group sizes are measured in denominator-note units.
	std::vector<std::uint8_t> pulse_grouping{2, 2};
};

inline bool is_valid_meter_hint(const MeterHint& hint) noexcept {
	if (hint.numerator == 0 || hint.denominator == 0) {
		return false;
	}

	const unsigned int denominator =
		static_cast<unsigned int>(hint.denominator);

	if ((denominator & (denominator - 1U)) != 0U) {
		return false;
	}

	if (hint.pulse_grouping.empty()) {
		return true;
	}

	unsigned int total = 0;
	for (const std::uint8_t group : hint.pulse_grouping) {
		if (group == 0) {
			return false;
		}
		total += static_cast<unsigned int>(group);
	}

	return total == static_cast<unsigned int>(hint.numerator);
}

// Core time is measured in quarter-note beats.
inline bool meter_length_beats(
	const MeterHint& hint,
	Rational& result
) noexcept {
	if (!is_valid_meter_hint(hint)) {
		return false;
	}

	return make_rational(
		static_cast<std::int64_t>(hint.numerator) * 4,
		static_cast<std::int64_t>(hint.denominator),
		result
	);
}

// Returns false if no deterministic conventional grouping can be inferred.
bool infer_pulse_grouping(
	const MeterHint& hint,
	std::vector<std::uint8_t>& grouping
);

struct MetricAccentParameters {
	double measure_downbeat = 1.0;
	double group_start = 0.80;
	double beat = 0.45;
	double subdivision = 0.20;
	double boundary_tolerance = 1.0e-9;
};

inline bool is_valid_metric_accent_parameters(
	const MetricAccentParameters& parameters
) noexcept {
	return std::isfinite(parameters.measure_downbeat) &&
		parameters.measure_downbeat >= 0.0 &&
		parameters.measure_downbeat <= 1.0 &&
		std::isfinite(parameters.group_start) &&
		parameters.group_start >= 0.0 &&
		parameters.group_start <= 1.0 &&
		std::isfinite(parameters.beat) &&
		parameters.beat >= 0.0 &&
		parameters.beat <= 1.0 &&
		std::isfinite(parameters.subdivision) &&
		parameters.subdivision >= 0.0 &&
		parameters.subdivision <= 1.0 &&
		std::isfinite(parameters.boundary_tolerance) &&
		parameters.boundary_tolerance > 0.0 &&
		parameters.boundary_tolerance <= 0.5;
}

// Accent is normalized to [0,1]. Returns false when grouping/phase is unknown.
bool metric_accent(
	const Rational& absolute_onset_beats,
	const MeterHint& hint,
	double& accent,
	const MetricAccentParameters& parameters =
		MetricAccentParameters{}
);

} // namespace prediction
