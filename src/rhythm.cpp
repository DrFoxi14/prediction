#include "prediction/rhythm.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace prediction {

bool infer_pulse_grouping(
	const MeterHint& hint,
	std::vector<std::uint8_t>& grouping
) {
	if (!is_valid_meter_hint(hint)) {
		return false;
	}
	if (!hint.pulse_grouping.empty()) {
		grouping = hint.pulse_grouping;
		return true;
	}

	std::vector<std::uint8_t> inferred;
	const unsigned int numerator =
		static_cast<unsigned int>(hint.numerator);

	if (numerator >= 6U && numerator % 3U == 0U) {
		for (unsigned int remaining = numerator;
			remaining > 0U;
			remaining -= 3U) {
			inferred.push_back(static_cast<std::uint8_t>(3U));
		}
	} else if (numerator == 5U) {
		inferred = {3U, 2U};
	} else if (numerator == 7U) {
		inferred = {2U, 2U, 3U};
	} else if (numerator == 4U) {
		inferred = {2U, 2U};
	} else if (numerator == 8U) {
		inferred = {3U, 3U, 2U};
	} else {
		inferred.assign(
			static_cast<std::size_t>(numerator),
			static_cast<std::uint8_t>(1U)
		);
	}

	grouping = std::move(inferred);
	return true;
}

bool metric_accent(
	const Rational& absolute_onset_beats,
	const MeterHint& hint,
	double& accent
) noexcept {
	if (!is_canonical_rational(absolute_onset_beats) ||
		absolute_onset_beats.num < 0 ||
		!is_valid_meter_hint(hint)) {
		return false;
	}

	std::vector<std::uint8_t> grouping;
	if (!infer_pulse_grouping(hint, grouping)) {
		return false;
	}

	double onset_beats = 0.0;
	if (!rational_to_double(absolute_onset_beats, onset_beats)) {
		return false;
	}

	const double denominator_units =
		onset_beats * static_cast<double>(hint.denominator) / 4.0;
	const double measure_units = static_cast<double>(hint.numerator);
	if (!std::isfinite(denominator_units) ||
		!std::isfinite(measure_units) ||
		measure_units <= 0.0) {
		return false;
	}

	double phase = std::fmod(denominator_units, measure_units);
	if (phase < 0.0) {
		phase += measure_units;
	}
	if (phase < 1.0e-9 ||
		std::abs(phase - measure_units) < 1.0e-9) {
		accent = 1.0;
		return true;
	}

	double group_start = 0.0;
	for (const std::uint8_t group : grouping) {
		group_start += static_cast<double>(group);
		if (std::abs(phase - group_start) < 1.0e-9) {
			accent = 0.80;
			return true;
		}
	}

	const double distance_to_unit =
		std::abs(phase - std::round(phase));
	accent = distance_to_unit < 1.0e-9 ? 0.45 : 0.20;
	return true;
}

} // namespace prediction
