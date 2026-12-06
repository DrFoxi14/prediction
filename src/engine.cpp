#include "prediction/engine.hpp"

#include "prediction/candidate_generator.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>

namespace prediction {
namespace {

constexpr double score_epsilon = 1.0e-12;

using ScalePattern = std::array<int, 7>;

constexpr std::array<ScalePattern, 7> scale_patterns{{
	{{0, 2, 4, 5, 7, 9, 11}},
	{{0, 2, 3, 5, 7, 9, 10}},
	{{0, 1, 3, 5, 7, 8, 10}},
	{{0, 2, 4, 6, 7, 9, 11}},
	{{0, 2, 4, 5, 7, 9, 10}},
	{{0, 2, 3, 5, 7, 8, 10}},
	{{0, 1, 3, 5, 6, 8, 10}}
}};

double clamp_unit(double value) noexcept {
	if (!std::isfinite(value)) {
		return 0.0;
	}
	return std::clamp(value, 0.0, 1.0);
}

int sign_of(int value) noexcept {
	return (value > 0) - (value < 0);
}

bool event_end(
	const MusicalEvent& event,
	Rational& result
) noexcept {
	return checked_add(event.onset, event.duration, result);
}

Rational next_onset_of(
	const std::vector<MusicalEvent>& history
) noexcept {
	Rational next{0, 1};
	for (const MusicalEvent& event : history) {
		Rational end;
		if (event_end(event, end) && rational_less(next, end)) {
			next = end;
		}
	}
	return next;
}

bool divide_rational(
	const Rational& value,
	std::int64_t divisor,
	Rational& result
) noexcept {
	if (!is_canonical_rational(value) || divisor <= 0) {
		return false;
	}
	std::int64_t denominator = 0;
	if (!checked_multiply_int64(value.den, divisor, denominator)) {
		return false;
	}
	return make_rational(value.num, denominator, result);
}

bool exact_phase(
	const Rational& onset,
	const Rational& period,
	Rational& phase
) noexcept {
	if (!is_canonical_rational(onset) ||
		onset.num < 0 ||
		!is_positive_rational(period)) {
		return false;
	}

	double onset_value = 0.0;
	double period_value = 0.0;
	if (!rational_to_double(onset, onset_value) ||
		!rational_to_double(period, period_value) ||
		period_value <= 0.0) {
		return false;
	}

	const double quotient = std::floor(onset_value / period_value);
	if (!std::isfinite(quotient) ||
		quotient < 0.0 ||
		quotient >= static_cast<double>(
			std::numeric_limits<std::int64_t>::max()
		)) {
		return false;
	}

	const std::int64_t whole_periods =
		static_cast<std::int64_t>(quotient);
	Rational multiplier{whole_periods, 1};
	Rational elapsed_periods;
	if (!checked_multiply(period, multiplier, elapsed_periods) ||
		!checked_subtract(onset, elapsed_periods, phase)) {
		return false;
	}

	int comparison = 0;
	return phase.num >= 0 &&
		rational_compare(phase, period, comparison) &&
		comparison < 0;
}

std::vector<const MusicalEvent*> sounding_events(
	const std::vector<MusicalEvent>& history
) {
	std::vector<const MusicalEvent*> result;
	result.reserve(history.size());
	for (const MusicalEvent& event : history) {
		if (event.type == EventType::Note &&
			event.midi_pitch.has_value()) {
			result.push_back(&event);
		}
	}
	return result;
}

double event_duration_value(
	const MusicalEvent& event,
	const GravityParameters& parameters
) {
	double value = parameters.duration_evidence_min;
	if (!rational_to_double(event.duration, value)) {
		return parameters.duration_evidence_min;
	}
	return std::clamp(
		value,
		parameters.duration_evidence_min,
		parameters.duration_evidence_max
	);
}

double event_accent(
	const MusicalContext& context,
	const MusicalEvent& event,
	const GravityParameters& parameters
) {
	if (context.meter_hint.has_value()) {
		double accent = parameters.pulse.neutral_accent_agreement;
		if (metric_accent(
			event.onset,
			*context.meter_hint,
			accent,
			parameters.metric_accent
		)) {
			return accent;
		}
	}

	if (context.tonal_state.pulse_state.beat_period.has_value()) {
		const Rational& period =
			*context.tonal_state.pulse_state.beat_period;
		Rational phase;
		if (exact_phase(event.onset, period, phase)) {
			double phase_value = 0.0;
			double period_value = 0.0;
			if (rational_to_double(phase, phase_value) &&
				rational_to_double(period, period_value) &&
				period_value > 0.0) {
				const double normalized = phase_value / period_value;
				return normalized <
					parameters.pulse.phase_start_fraction
					? parameters.pulse.phase_start_accent
					: parameters.pulse.phase_other_accent;
			}
		}
	}
	return parameters.pulse.neutral_accent_agreement;
}

bool pitch_in_scale(
	std::int16_t midi_pitch,
	const KeyHypothesis& key
) noexcept {
	if (!is_valid_key_hypothesis(key) ||
		!is_valid_midi_pitch(midi_pitch)) {
		return false;
	}
	const int pitch_class =
		static_cast<int>(midi_pitch % 12);
	const int relative =
		(pitch_class - static_cast<int>(key.tonic_pitch_class) + 12) % 12;
	const std::size_t mode =
		static_cast<std::size_t>(key.mode);
	for (const int interval : scale_patterns[mode]) {
		if (relative == interval) {
			return true;
		}
	}
	return false;
}

int scale_degree(
	std::int16_t midi_pitch,
	const KeyHypothesis& key
) noexcept {
	if (!is_valid_key_hypothesis(key) ||
		!is_valid_midi_pitch(midi_pitch)) {
		return 0;
	}
	const int relative =
		(static_cast<int>(midi_pitch % 12) -
			static_cast<int>(key.tonic_pitch_class) + 12) % 12;
	const std::size_t mode =
		static_cast<std::size_t>(key.mode);
	for (std::size_t index = 0;
		index < scale_patterns[mode].size();
		++index) {
		if (relative == scale_patterns[mode][index]) {
			return static_cast<int>(index) + 1;
		}
	}
	return 0;
}

HarmonyRole role_for_degree(int degree) noexcept {
	switch (degree) {
		case 1:
		case 3:
		case 6:
			return HarmonyRole::Tonic;
		case 2:
		case 4:
			return HarmonyRole::Predominant;
		case 5:
		case 7:
			return HarmonyRole::Dominant;
		default:
			return HarmonyRole::Unknown;
	}
}

double scale_stability(
	int degree,
	const GravityParameters& parameters
) noexcept {
	const std::size_t index =
		degree >= 0 && degree <= 7
			? static_cast<std::size_t>(degree)
			: 0U;
	return parameters.scale_degree_stability[index];
}

std::vector<Rational> recent_iois(
	const std::vector<MusicalEvent>& history,
	unsigned maximum
) {
	const std::vector<const MusicalEvent*> notes =
		sounding_events(history);
	std::vector<Rational> intervals;
	if (notes.size() < 2U) {
		return intervals;
	}

	const std::size_t begin =
		notes.size() > static_cast<std::size_t>(maximum) + 1U
			? notes.size() - static_cast<std::size_t>(maximum) - 1U
			: 0U;
	for (std::size_t index = begin + 1U;
		index < notes.size();
		++index) {
		Rational difference;
		if (checked_subtract(
			notes[index]->onset,
			notes[index - 1U]->onset,
			difference
		) && is_positive_rational(difference)) {
			intervals.push_back(difference);
		}
	}
	return intervals;
}

struct PulseEstimate {
	std::optional<Rational> period;
	Rational phase{0, 1};
	double confidence = 0.0;
	std::vector<std::uint8_t> grouping;
	double phrase_boundary = 0.0;
	std::uint32_t events_in_phrase = 0;
	bool phase_unknown = true;
};

PulseEstimate estimate_pulse(
	const std::vector<MusicalEvent>& history,
	const std::optional<MeterHint>& meter_hint,
	const GravityParameters& gravity
) {
	const PulseInferenceParameters& parameters = gravity.pulse;
	PulseEstimate estimate;
	if (meter_hint.has_value()) {
		Rational beat;
		std::vector<std::uint8_t> grouping;
		if (!infer_pulse_grouping(*meter_hint, grouping)) {
			return estimate;
		}
		bool compound_grouping =
			!grouping.empty() &&
			grouping.front() == parameters.compound_group_size;
		for (const std::uint8_t group : grouping) {
			compound_grouping =
				compound_grouping &&
				group == parameters.compound_group_size;
		}
		const std::int64_t pulse_units = compound_grouping
			? static_cast<std::int64_t>(
				parameters.compound_group_size
			)
			: 1;
		if (make_rational(
			4 * pulse_units,
			static_cast<std::int64_t>(meter_hint->denominator),
			beat
		)) {
			estimate.period = beat;
			if (history.empty() ||
				!exact_phase(
					next_onset_of(history),
					beat,
					estimate.phase
				)) {
				estimate.phase_unknown = true;
			} else {
				estimate.phase_unknown = false;
			}
			estimate.confidence = 1.0;
			estimate.grouping = std::move(grouping);
		}
	} else {
		const std::vector<Rational> iois =
			recent_iois(history, parameters.max_recent_iois);
		const std::vector<const MusicalEvent*> pulse_notes =
			sounding_events(history);
		const std::size_t pulse_note_offset =
			pulse_notes.size() > iois.size() + 1U
				? pulse_notes.size() - iois.size() - 1U
				: 0U;
		std::vector<Rational> periods;
		for (const Rational& interval : iois) {
			for (unsigned subdivision = 1U;
				subdivision <= parameters.max_ioi_subdivision;
				++subdivision) {
				Rational candidate;
				if (divide_rational(
					interval,
					static_cast<std::int64_t>(subdivision),
					candidate
				) && is_positive_rational(candidate)) {
					const bool duplicate = std::any_of(
						periods.begin(),
						periods.end(),
						[&candidate](const Rational& existing) {
							return rational_equal(existing, candidate);
						}
					);
					if (!duplicate) {
						periods.push_back(candidate);
					}
				}
			}
		}

		double best_score = -1.0;
		double second_score = -1.0;
		for (const Rational& candidate : periods) {
			double period_value = 0.0;
			if (!rational_to_double(candidate, period_value) ||
				period_value <= 0.0) {
				continue;
			}

			double score = 0.0;
			double total_weight = 0.0;
			for (std::size_t reverse = 0;
				reverse < iois.size();
				++reverse) {
				const std::size_t index =
					iois.size() - reverse - 1U;
				double interval_value = 0.0;
				if (!rational_to_double(iois[index], interval_value)) {
					continue;
				}
				const double multiple = interval_value / period_value;
				const double nearest = std::max(1.0, std::round(multiple));
				const double error =
					std::abs(multiple - nearest) / nearest;
				const double tolerance = std::max(
					parameters.ioi_match_tolerance,
					parameters.minimum_ioi_match_tolerance
				);
				const double recency = std::exp(
					-parameters.pulse_recency_decay *
					static_cast<double>(reverse)
				);

				double accent_agreement =
					parameters.neutral_accent_agreement;
				const std::size_t attack_index =
					pulse_note_offset + index + 1U;
				if (attack_index < pulse_notes.size()) {
					const MusicalEvent& attack =
						*pulse_notes[attack_index];
					Rational phase;
					if (exact_phase(
						attack.onset,
						candidate,
						phase
					)) {
						accent_agreement =
							phase.num == 0
								? parameters.aligned_accent_agreement
								: parameters.unaligned_accent_agreement;
					}
					const double duration_accent = clamp_unit(
						std::log2(
							1.0 + event_duration_value(attack, gravity)
						) / parameters.duration_accent_log_scale
					);
					const double velocity_accent =
						static_cast<double>(attack.velocity) / 127.0;
					const double accent_weight =
						parameters.duration_accent_weight +
						parameters.velocity_accent_weight;
					const double observed_accent =
						accent_weight > 0.0
							? (
								parameters.duration_accent_weight *
									duration_accent +
								parameters.velocity_accent_weight *
									velocity_accent
							) / accent_weight
							: parameters.neutral_accent_agreement;
					accent_agreement = 1.0 -
						std::abs(accent_agreement - observed_accent);
				}

				const double weight = recency;
				const double interval_match =
					std::exp(-error / tolerance);
				score += weight * (
					parameters.interval_match_score_weight *
						interval_match +
					parameters.accent_agreement_score_weight *
						accent_agreement
				);
				total_weight += weight;
			}
			if (total_weight > 0.0) {
				score /= total_weight;
			}
			if (score > best_score + score_epsilon ||
				(std::abs(score - best_score) <= score_epsilon &&
					estimate.period.has_value() &&
					rational_less(*estimate.period, candidate))) {
				second_score = best_score;
				best_score = score;
				estimate.period = candidate;
			} else if (score > second_score) {
				second_score = score;
			}
		}

		if (estimate.period.has_value()) {
			const double margin = std::max(
				0.0,
				best_score - std::max(0.0, second_score)
			);
			estimate.confidence = clamp_unit(
				parameters.confidence_base +
					parameters.confidence_margin_weight * margin
			);
			if (history.empty() ||
				!exact_phase(
					next_onset_of(history),
					*estimate.period,
					estimate.phase
				)) {
				estimate.phase_unknown = true;
			} else {
				estimate.phase_unknown = false;
			}
		}
	}

	if (!history.empty()) {
		estimate.events_in_phrase = 1U;
		double latest_gap = 0.0;
		const std::vector<const MusicalEvent*> notes =
			sounding_events(history);
		if (notes.size() >= 2U) {
			Rational ioI;
			if (checked_subtract(
				notes.back()->onset,
				notes[notes.size() - 2U]->onset,
				ioI
			)) {
				rational_to_double(ioI, latest_gap);
			}
			for (std::size_t index = notes.size() - 1U;
				index > 0U;
				--index) {
				Rational gap;
				double gap_value = 0.0;
				if (checked_subtract(
					notes[index]->onset,
					notes[index - 1U]->onset,
					gap
				) && rational_to_double(gap, gap_value) &&
					estimate.period.has_value()) {
					double beat = 0.0;
					if (rational_to_double(*estimate.period, beat) &&
						gap_value > beat *
							parameters.phrase_rest_gap_factor) {
						break;
					}
				}
				++estimate.events_in_phrase;
				if (estimate.events_in_phrase >=
					parameters.max_phrase_events) {
					break;
				}
			}
		}
		if (history.back().type == EventType::Rest &&
			estimate.period.has_value()) {
			double rest_length = 0.0;
			double beat = 0.0;
			if (rational_to_double(history.back().duration, rest_length) &&
				rational_to_double(*estimate.period, beat) &&
				beat > 0.0) {
				estimate.phrase_boundary = clamp_unit(
					rest_length /
					(beat * parameters.phrase_rest_gap_factor)
				);
			}
		} else if (estimate.period.has_value() && latest_gap > 0.0) {
			double beat = 0.0;
			if (rational_to_double(*estimate.period, beat) &&
				beat > 0.0 &&
				latest_gap > beat * parameters.phrase_rest_gap_factor) {
				estimate.phrase_boundary = clamp_unit(
					(latest_gap / beat) /
					(parameters.phrase_rest_half_factor *
						parameters.phrase_rest_gap_factor)
				);
			}
		}
		const unsigned int primary_remainder =
			estimate.events_in_phrase %
				parameters.phrase_primary_period_events;
		const unsigned int secondary_remainder =
			estimate.events_in_phrase %
				parameters.phrase_secondary_period_events;
		const double phrase_symmetry =
			primary_remainder == 0U
				? parameters.phrase_primary_boundary_score
				: (secondary_remainder == 0U
					? parameters.phrase_secondary_boundary_score
					: parameters.phrase_other_boundary_score);
		const double symmetry_weight =
			parameters.phrase_symmetry_weight;
		estimate.phrase_boundary = clamp_unit(
			(1.0 - symmetry_weight) *
				estimate.phrase_boundary +
			symmetry_weight * phrase_symmetry *
				estimate.confidence
		);
	}
	return estimate;
}

TonalState infer_tonal_state(
	const std::vector<MusicalEvent>& history,
	const std::optional<MeterHint>& meter_hint,
	const std::optional<HarmonicHint>& harmonic_hint,
	const GravityParameters& parameters
) {
	TonalState state;
	const PulseEstimate pulse = estimate_pulse(
		history,
		meter_hint,
		parameters
	);
	state.pulse_state.beat_period = pulse.period;
	state.pulse_state.phase = pulse.phase;
	state.pulse_state.confidence = pulse.confidence;
	state.pulse_state.pulse_grouping = pulse.grouping;
	state.pulse_state.phrase_boundary_strength =
		pulse.phrase_boundary;
	state.pulse_state.events_in_phrase = pulse.events_in_phrase;
	state.pulse_state.phase_unknown = pulse.phase_unknown;

	const std::vector<const MusicalEvent*> notes =
		sounding_events(history);
	if (notes.empty()) {
		state.entropy = 1.0;
		return state;
	}

	double current_time = 0.0;
	Rational end = next_onset_of(history);
	rational_to_double(end, current_time);

	MusicalContext evidence_context;
	evidence_context.meter_hint = meter_hint;
	evidence_context.harmonic_hint = harmonic_hint;
	evidence_context.tonal_state = state;

	const double log_key_count = std::log(84.0);
	std::vector<double> evidence;
	evidence.reserve(84U);
	double best_probability = -1.0;
	std::size_t best_index = 0U;

	for (std::uint8_t tonic = 0U; tonic < 12U; ++tonic) {
		for (std::uint8_t mode = 0U; mode < 7U; ++mode) {
			const KeyHypothesis key{
				tonic,
				static_cast<Mode>(mode)
			};
			double weighted_evidence = parameters.tonal_prior_mass;
			double total_mass = parameters.tonal_prior_mass;

			for (const MusicalEvent* event : notes) {
				double onset = 0.0;
				rational_to_double(event->onset, onset);
				const double elapsed = std::max(
					0.0,
					current_time - onset
				);
				const double accent = event_accent(
					evidence_context,
					*event,
					parameters
				);
				const double mass =
					event_duration_value(*event, parameters) *
					(1.0 + parameters.metric_evidence_weight * accent) *
					std::exp(-parameters.tonal_memory_decay * elapsed);
				const double compatibility =
					pitch_in_scale(*event->midi_pitch, key)
						? 1.0
						: parameters.out_of_scale_compatibility;
				weighted_evidence += mass * compatibility;
				total_mass += mass;
			}

			double normalized =
				weighted_evidence / std::max(total_mass, score_epsilon);
			if (harmonic_hint.has_value() &&
				!harmonic_hint->chord_tones.empty()) {
				double compatible = 0.0;
				for (const std::int16_t pitch :
					harmonic_hint->chord_tones) {
					if (pitch_in_scale(pitch, key)) {
						compatible += 1.0;
					}
				}
				const double hint_fraction = compatible /
					static_cast<double>(
						harmonic_hint->chord_tones.size()
					);
				normalized += parameters.harmonic_hint_weight *
					harmonic_hint->strength *
					(parameters.harmonic_hint_evidence_base +
					parameters.harmonic_hint_evidence_scale *
						hint_fraction);
			}
			evidence.push_back(normalized);
		}
	}

	const double maximum_evidence = *std::max_element(
		evidence.begin(),
		evidence.end()
	);
	double probability_sum = 0.0;
	for (const double value : evidence) {
		const double probability = std::exp(
			(value - maximum_evidence) /
			parameters.tonal_temperature
		);
		state.distribution.push_back(TonalHypothesisProbability{
			KeyHypothesis{
				static_cast<std::uint8_t>(
					state.distribution.size() / 7U
				),
				static_cast<Mode>(
					state.distribution.size() % 7U
				)
			},
			probability,
			value
		});
		probability_sum += probability;
	}
	if (probability_sum <= 0.0 ||
		!std::isfinite(probability_sum)) {
		state.distribution.clear();
		state.entropy = 1.0;
		return state;
	}

	double entropy = 0.0;
	for (TonalHypothesisProbability& item : state.distribution) {
		item.probability /= probability_sum;
		if (item.probability > best_probability) {
			best_probability = item.probability;
			best_index = static_cast<std::size_t>(
				&item - state.distribution.data()
			);
		}
		if (item.probability > 0.0) {
			entropy -= item.probability *
				std::log(item.probability);
		}
	}
	state.entropy = clamp_unit(entropy / log_key_count);
	state.dominant_hypothesis =
		state.distribution[best_index].hypothesis;

	const MusicalEvent* latest = notes.back();
	int selected_degree = 0;
	HarmonyRole selected_role = HarmonyRole::Unknown;
	double best_degree_mass = 0.0;
	if (state.dominant_hypothesis.has_value()) {
		selected_degree = scale_degree(
			*latest->midi_pitch,
			*state.dominant_hypothesis
		);
		selected_role = role_for_degree(selected_degree);
		best_degree_mass = selected_degree > 0
			? state.distribution[best_index].probability
			: 0.0;
	}
	state.harmonic_function.scale_degree =
		static_cast<std::uint8_t>(selected_degree);
	state.harmonic_function.role = selected_role;
	state.harmonic_function.confidence =
		clamp_unit(best_degree_mass);

	if (state.dominant_hypothesis.has_value()) {
		const KeyHypothesis& key = *state.dominant_hypothesis;
		const std::size_t mode =
			static_cast<std::size_t>(key.mode);
		const double leading_interval =
			12.0 -
			static_cast<double>(scale_patterns[mode][6]);
		const bool has_leading_tone =
			std::abs(
				leading_interval -
				parameters.leading_tone_to_tonic_semitones
			) <= score_epsilon;
		const bool has_tendency =
			(selected_degree == 7 && has_leading_tone) ||
			selected_degree == 4;
		if (has_tendency) {
			const int target_interval = selected_degree == 7
				? scale_patterns[mode][0]
				: scale_patterns[mode][2];
			state.tendency.active = true;
			state.tendency.target_pitch_class =
				static_cast<std::uint8_t>(
					(static_cast<int>(key.tonic_pitch_class) +
						target_interval) % 12
				);
			state.tendency.target_scale_degree =
				selected_degree == 7
					? static_cast<std::uint8_t>(1U)
					: static_cast<std::uint8_t>(3U);
			state.tendency.strength = clamp_unit(
				state.harmonic_function.confidence *
				(selected_degree == 7
					? parameters.leading_tendency_strength
					: parameters.subdominant_tendency_strength)
			);
		}
	}
	if (!history.empty() &&
		history.back().type == EventType::Rest &&
		state.tendency.active) {
		state.tendency.strength *= std::exp(
			-parameters.tonal_memory_decay *
			event_duration_value(history.back(), parameters)
		);
		if (state.tendency.strength <
			parameters.minimum_tendency_strength) {
			state.tendency = TendencyState{};
		}
	}
	return state;
}

double metric_accent_for(
	const MusicalContext& context,
	const Rational& onset,
	const GravityParameters& parameters
) {
	if (context.meter_hint.has_value()) {
		double value = parameters.pulse.neutral_accent_agreement;
		if (metric_accent(
			onset,
			*context.meter_hint,
			value,
			parameters.metric_accent
		)) {
			return value;
		}
	}
	if (context.tonal_state.pulse_state.beat_period.has_value()) {
		Rational phase;
		const Rational& period =
			*context.tonal_state.pulse_state.beat_period;
		if (exact_phase(onset, period, phase)) {
			double phase_value = 0.0;
			double period_value = 0.0;
			if (rational_to_double(phase, phase_value) &&
				rational_to_double(period, period_value) &&
				period_value > 0.0) {
				return phase_value / period_value <
					parameters.pulse.phase_start_fraction
					? parameters.pulse.phase_start_accent
					: parameters.pulse.phase_other_accent;
			}
		}
	}
	return parameters.pulse.neutral_accent_agreement;
}

struct GroupPosition {
	bool known = false;
	double remaining = 0.0;
	double length = 0.0;
};

GroupPosition pulse_group_position(
	const MusicalContext& context,
	const Rational& onset,
	double phase_tolerance
) {
	GroupPosition position;
	if (!context.meter_hint.has_value()) {
		return position;
	}
	const MeterHint& meter = *context.meter_hint;
	std::vector<std::uint8_t> grouping;
	if (!infer_pulse_grouping(meter, grouping)) {
		return position;
	}
	double onset_beats = 0.0;
	if (!rational_to_double(onset, onset_beats)) {
		return position;
	}
	const double units =
		onset_beats * static_cast<double>(meter.denominator) / 4.0;
	const double measure = static_cast<double>(meter.numerator);
	if (!std::isfinite(units) || measure <= 0.0) {
		return position;
	}
	double phase = std::fmod(units, measure);
	if (phase < 0.0) {
		phase += measure;
	}
	double group_start = 0.0;
	for (const std::uint8_t group : grouping) {
		const double group_length = static_cast<double>(group);
		const double group_end = group_start + group_length;
		if (phase >= group_start - phase_tolerance &&
			phase < group_end - phase_tolerance) {
			position.known = true;
			position.length =
				group_length * 4.0 /
				static_cast<double>(meter.denominator);
			position.remaining =
				(group_end - phase) * 4.0 /
				static_cast<double>(meter.denominator);
			return position;
		}
		group_start = group_end;
	}
	return position;
}

double duration_continuity(
	const MusicalContext& context,
	const Rational& onset,
	const Rational& duration,
	const MicroParameters& parameters
) {
	double ratio_score = parameters.neutral_rhythm_score;
	double candidate_duration = 0.0;
	if (!rational_to_double(duration, candidate_duration) ||
		candidate_duration <= 0.0) {
		return ratio_score;
	}

	const std::vector<const MusicalEvent*> notes =
		sounding_events(context.history);
	if (!notes.empty()) {
		double previous_duration = 0.0;
		if (rational_to_double(
			notes.back()->duration,
			previous_duration
		) && previous_duration > 0.0) {
			ratio_score = std::exp(
				-parameters.rhythmic_ratio_decay *
				std::abs(std::log2(
					candidate_duration / previous_duration
				))
			);
		}
	}

	const GroupPosition group = pulse_group_position(
		context,
		onset,
		parameters.metric_phase_tolerance
	);
	double completion = parameters.neutral_rhythm_score;
	if (group.known && group.length > 0.0) {
		completion = std::exp(
			-parameters.pulse_group_completion_decay *
			std::abs(candidate_duration - group.remaining) /
			group.length
		);
	}
	const double weight =
		parameters.pulse_group_completion_weight;
	return clamp_unit(
		(1.0 - weight) * ratio_score +
		weight * completion
	);
}

double recent_rest_pattern(
	const MusicalContext& context,
	const MicroParameters& parameters
) noexcept {
	if (context.history.empty()) {
		return 0.0;
	}
	const std::size_t count = std::min<std::size_t>(
		context.history.size(),
		static_cast<std::size_t>(
			parameters.rest_pattern_recent_events
		)
	);
	std::size_t rests = 0U;
	for (std::size_t offset = 0U; offset < count; ++offset) {
		const std::size_t index =
			context.history.size() - offset - 1U;
		if (context.history[index].type == EventType::Rest) {
			++rests;
		}
	}
	return static_cast<double>(rests) /
		static_cast<double>(count);
}

double micro_score(
	const MusicalContext& context,
	const MusicalEvent& candidate,
	const EngineParameters& parameters
) {
	const MicroParameters& micro = parameters.micro;
	const double accent = metric_accent_for(
		context,
		candidate.onset,
		parameters.gravity
	);
	const double rhythm = duration_continuity(
		context,
		candidate.onset,
		candidate.duration,
		micro
	);

	if (candidate.type == EventType::Rest) {
		const double phrase_boundary =
			context.tonal_state.pulse_state.phrase_boundary_strength;
		const double propensity = clamp_unit(
			micro.rest_base_weight +
			micro.rest_weak_pulse_weight * (1.0 - accent) +
			micro.rest_phrase_boundary_weight * phrase_boundary +
			micro.rest_pattern_weight *
				recent_rest_pattern(context, micro)
		);
		return clamp_unit(
			micro.rest_rhythm_weight * rhythm +
			micro.rest_propensity_weight * propensity
		);
	}

	const std::vector<const MusicalEvent*> notes =
		sounding_events(context.history);
	if (notes.empty() || !candidate.midi_pitch.has_value()) {
		return clamp_unit(
			micro.directional_weight *
				micro.neutral_direction_score +
			micro.step_weight * micro.neutral_step_score +
			micro.rhythmic_weight * rhythm
		);
	}

	const std::int16_t last_pitch = *notes.back()->midi_pitch;
	const int delta = static_cast<int>(*candidate.midi_pitch) -
		static_cast<int>(last_pitch);
	int previous_interval = 0;
	if (notes.size() >= 2U) {
		previous_interval =
			static_cast<int>(*notes.back()->midi_pitch) -
			static_cast<int>(
				*notes[notes.size() - 2U]->midi_pitch
			);
	}

	double inertia = micro.neutral_direction_score;
	if (previous_interval != 0) {
		if (delta == 0) {
			inertia = 0.0;
		} else {
			inertia = sign_of(delta) == sign_of(previous_interval)
				? 1.0
				: 0.0;
		}
	}

	const int absolute_delta = std::abs(delta);
	const double step_score = absolute_delta == 0
		? micro.repetition_step_score
		: std::exp(
			-micro.step_decay *
			static_cast<double>(std::max(
				0,
				absolute_delta -
					static_cast<int>(micro.step_base_semitones)
			))
		);

	double leap_activation = 0.0;
	const int absolute_previous = std::abs(previous_interval);
	const int threshold =
		static_cast<int>(micro.leap_threshold_semitones);
	if (absolute_previous >= threshold) {
		leap_activation = 1.0 - std::exp(
			-micro.leap_growth_rate *
			static_cast<double>(
				absolute_previous - threshold +
					static_cast<int>(
						micro.leap_activation_offset_semitones
					)
			)
		);
	}

	double return_score = 0.0;
	if (previous_interval != 0 &&
		delta != 0 &&
		sign_of(delta) != sign_of(previous_interval)) {
		for (const std::uint8_t recovery_step :
			micro.recovery_step_semitones) {
			const double recovery_score = std::exp(
				-micro.return_step_decay *
				std::abs(
					static_cast<double>(absolute_delta) -
					static_cast<double>(recovery_step)
				)
			);
			return_score = std::max(
				return_score,
				recovery_score
			);
		}
	}

	const double direction_score =
		(1.0 - micro.inertia_leap_attenuation *
			leap_activation) * inertia +
		leap_activation * return_score;

	return clamp_unit(
		micro.directional_weight * direction_score +
		micro.step_weight * step_score +
		micro.rhythmic_weight * rhythm
	);
}

int role_index(HarmonyRole role) noexcept {
	switch (role) {
		case HarmonyRole::Tonic: return 1;
		case HarmonyRole::Predominant: return 2;
		case HarmonyRole::Dominant: return 3;
		case HarmonyRole::Unknown: return 0;
	}
	return 0;
}

double hint_pitch_compatibility(
	const HarmonicHint& hint,
	std::int16_t pitch,
	const GravityParameters& parameters
) noexcept {
	double score = parameters.harmonic_hint_unlisted_score;
	for (const std::int16_t chord_pitch : hint.chord_tones) {
		if (midi_pitch_class(chord_pitch) == midi_pitch_class(pitch)) {
			score = 1.0;
			break;
		}
	}
	if (hint.bass_midi_pitch.has_value() &&
		midi_pitch_class(*hint.bass_midi_pitch) ==
			midi_pitch_class(pitch)) {
		score = std::max(score, parameters.harmonic_hint_bass_score);
	}
	return score;
}

double gravity_score(
	const MusicalContext& context,
	const MusicalEvent& candidate,
	const TonalState& tonal,
	const EngineParameters& parameters
) {
	if (candidate.type == EventType::Rest ||
		!candidate.midi_pitch.has_value()) {
		return parameters.gravity.neutral_stability;
	}

	const GravityParameters& gravity = parameters.gravity;
	const double accent = metric_accent_for(
		context,
		candidate.onset,
		gravity
	);
	const double duration = event_duration_value(candidate, gravity);
	const double duration_strength = clamp_unit(
		std::log2(1.0 + duration) /
			gravity.duration_strength_log_scale
	);
	const double metric_strength = clamp_unit(
		gravity.stability_base +
		gravity.stability_metric_weight * accent +
		gravity.stability_duration_weight * duration_strength
	);

	double stability = 0.0;
	for (const TonalHypothesisProbability& item :
		tonal.distribution) {
		const int degree = scale_degree(
			*candidate.midi_pitch,
			item.hypothesis
		);
		const double stable = scale_stability(degree, gravity);
		const double baseline = degree == 0
			? gravity.out_of_scale_baseline
			: gravity.in_scale_baseline;
		stability += item.probability * (
			metric_strength * stable +
			(1.0 - metric_strength) * baseline
		);
	}
	if (tonal.distribution.empty()) {
		stability = gravity.neutral_stability;
	}

	double resolution = gravity.neutral_resolution;
	const int candidate_role = [&tonal, &candidate]() {
		if (!tonal.dominant_hypothesis.has_value()) {
			return 0;
		}
		const int degree = scale_degree(
			*candidate.midi_pitch,
			*tonal.dominant_hypothesis
		);
		return role_index(role_for_degree(degree));
	}();
	const int previous_role =
		role_index(tonal.harmonic_function.role);
	if (candidate_role >= 0 && candidate_role <= 3 &&
		previous_role >= 0 && previous_role <= 3) {
		resolution = gravity.harmonic_transition_weights[
			static_cast<std::size_t>(previous_role)
		][static_cast<std::size_t>(candidate_role)];
	}

	if (tonal.tendency.active &&
		tonal.tendency.target_pitch_class.has_value() &&
		midi_pitch_class(*candidate.midi_pitch) ==
			static_cast<std::int8_t>(
				*tonal.tendency.target_pitch_class
			)) {
		resolution = std::max(
			resolution,
			tonal.tendency.strength
		);
	}

	if (context.harmonic_hint.has_value()) {
		const double hint = hint_pitch_compatibility(
			*context.harmonic_hint,
			*candidate.midi_pitch,
			gravity
		);
		resolution = clamp_unit(
			(1.0 - gravity.harmonic_hint_weight *
				context.harmonic_hint->strength) *
				resolution +
			gravity.harmonic_hint_weight *
				context.harmonic_hint->strength * hint
		);
	}

	return clamp_unit(
		gravity.stability_weight * stability +
		gravity.resolution_weight * resolution
	);
}

StructuralToken make_structural_token(
	const MusicalEvent& previous,
	const MusicalEvent& current
) noexcept {
	StructuralToken token;
	token.event_type = current.type;
	if (current.type == EventType::Note &&
		previous.type == EventType::Note &&
		previous.midi_pitch.has_value() &&
		current.midi_pitch.has_value()) {
		token.has_chromatic_interval = true;
		token.chromatic_interval = static_cast<std::int16_t>(
			static_cast<int>(*current.midi_pitch) -
			static_cast<int>(*previous.midi_pitch)
		);
		token.contour = static_cast<std::int8_t>(
			sign_of(static_cast<int>(*current.midi_pitch) -
				static_cast<int>(*previous.midi_pitch))
		);
	}
	Rational reciprocal_previous;
	if (make_rational(
		previous.duration.den,
		previous.duration.num,
		reciprocal_previous
	)) {
		Rational ratio;
		if (checked_multiply(
			current.duration,
			reciprocal_previous,
			ratio
		) && is_positive_rational(ratio)) {
			token.duration_ratio = ratio;
		}
	}
	return token;
}

void rebuild_structural_index(
	MusicalContext& context,
	const MemoryParameters& parameters
) {
	StructuralMemory memory;
	memory.suffix_index.nodes.clear();
	memory.suffix_index.nodes.emplace_back();
	const std::vector<MusicalEvent>& history = context.history;
	if (history.size() < 2U) {
		context.structural_memory = std::move(memory);
		return;
	}

	const std::size_t max_order = std::min<std::size_t>(
		static_cast<std::size_t>(parameters.max_motif_order),
		history.size() - 1U
	);
	const std::size_t min_order =
		static_cast<std::size_t>(parameters.min_motif_order);
	for (std::size_t end = 1U; end < history.size(); ++end) {
		for (std::size_t order = min_order;
			order <= max_order;
			++order) {
			if (order > end + 1U) {
				continue;
			}
			const std::size_t start = end + 1U - order;
			std::uint32_t node_index = 0U;
			bool complete = true;
			for (std::size_t index = start; index <= end; ++index) {
				const StructuralToken token = index == 0U
					? StructuralToken{
						history[index].type,
						false,
						0,
						0,
						Rational{1, 1}
					}
					: make_structural_token(
						history[index - 1U],
						history[index]
					);
				const std::uint32_t parent_index = node_index;
				auto edge = memory.suffix_index.nodes[
					static_cast<std::size_t>(parent_index)
				].edges.find(token);
				if (edge == memory.suffix_index.nodes[
					static_cast<std::size_t>(parent_index)
				].edges.end()) {
					if (memory.suffix_index.nodes.size() >=
						static_cast<std::size_t>(
							parameters.max_suffix_nodes
						)) {
						complete = false;
						break;
					}
					const std::uint32_t child_index =
						static_cast<std::uint32_t>(
							memory.suffix_index.nodes.size()
						);
					memory.suffix_index.nodes.emplace_back();
					memory.suffix_index.nodes[
						static_cast<std::size_t>(parent_index)
					].edges.emplace(token, child_index);
					node_index = child_index;
				} else {
					node_index = edge->second;
				}
			}
			if (complete && node_index <
				memory.suffix_index.nodes.size()) {
				std::vector<std::uint64_t>& occurrences =
					memory.suffix_index.nodes[node_index]
						.occurrence_indices;
				if (occurrences.size() >=
					static_cast<std::size_t>(
						parameters.max_occurrences_per_node
					)) {
					occurrences.erase(occurrences.begin());
				}
				occurrences.push_back(
					static_cast<std::uint64_t>(end)
				);
			}
		}
	}
	memory.suffix_index.indexed_event_count =
		static_cast<std::uint32_t>(
			std::min<std::size_t>(
				history.size(),
				static_cast<std::size_t>(
					std::numeric_limits<std::uint32_t>::max()
				)
			)
		);
	context.structural_memory = std::move(memory);
}

double rhythm_ratio_similarity(
	const MusicalEvent& left_previous,
	const MusicalEvent& left_current,
	const MusicalEvent& right_previous,
	const MusicalEvent& right_current,
	double maximum_distance
) noexcept {
	const StructuralToken left = make_structural_token(
		left_previous,
		left_current
	);
	const StructuralToken right = make_structural_token(
		right_previous,
		right_current
	);
	double left_ratio = 0.0;
	double right_ratio = 0.0;
	if (!rational_to_double(left.duration_ratio, left_ratio) ||
		!rational_to_double(right.duration_ratio, right_ratio) ||
		left_ratio <= 0.0 ||
		right_ratio <= 0.0) {
		return 0.0;
	}
	const double distance = std::abs(
		std::log2(left_ratio / right_ratio)
	);
	return clamp_unit(1.0 - distance /
		std::max(maximum_distance, score_epsilon));
}

bool event_shape_equal(
	const MusicalEvent& left,
	const MusicalEvent& right
) noexcept {
	return left.type == right.type;
}

double memory_score(
	const MusicalContext& context,
	const MusicalEvent& candidate,
	const TonalState& tonal,
	const MemoryParameters& parameters
) {
	const std::vector<MusicalEvent>& history = context.history;
	if (history.size() < 2U) {
		return parameters.neutral_score;
	}

	const std::size_t max_order = std::min<std::size_t>(
		static_cast<std::size_t>(parameters.max_motif_order),
		history.size() - 1U
	);
	const std::size_t min_order =
		static_cast<std::size_t>(parameters.min_motif_order);
	double motif_evidence = 0.0;
	double contour_evidence = 0.0;
	double rhythm_evidence = 0.0;

	std::vector<bool> occurrence_seen(history.size(), false);
	for (std::size_t order = min_order;
		order <= max_order;
		++order) {
		std::fill(
			occurrence_seen.begin(),
			occurrence_seen.end(),
			false
		);
		if (order >= history.size()) {
			continue;
		}
		const std::size_t current_start =
			history.size() - order;
		std::vector<std::size_t> occurrence_starts;
		if (context.structural_memory.suffix_index.indexed_event_count ==
			history.size()) {
			const auto& nodes =
				context.structural_memory.suffix_index.nodes;
			std::uint32_t node_index = 0U;
			bool suffix_found = !nodes.empty();
			for (std::size_t index = current_start;
				suffix_found && index < history.size();
				++index) {
				const StructuralToken token = make_structural_token(
					history[index - 1U],
					history[index]
				);
				const auto edge = nodes[
					static_cast<std::size_t>(node_index)
				].edges.find(token);
				if (edge == nodes[
					static_cast<std::size_t>(node_index)
				].edges.end()) {
					suffix_found = false;
				} else {
					node_index = edge->second;
				}
			}
			if (suffix_found &&
				static_cast<std::size_t>(node_index) < nodes.size()) {
				for (const std::uint64_t occurrence_end :
					nodes[static_cast<std::size_t>(node_index)]
						.occurrence_indices) {
					const std::size_t end_index =
						static_cast<std::size_t>(occurrence_end);
					if (end_index + 1U >= order &&
						end_index + 1U < history.size()) {
						const std::size_t occurrence_start =
							end_index + 1U - order;
						if (!occurrence_seen[occurrence_start]) {
							occurrence_starts.push_back(
								occurrence_start
							);
							occurrence_seen[occurrence_start] = true;
						}
					}
				}
			}
		}
		if (tonal.dominant_hypothesis.has_value() ||
			occurrence_starts.empty()) {
			for (std::size_t occurrence = 0U;
				occurrence + order < history.size();
				++occurrence) {
				if (!occurrence_seen[occurrence]) {
					occurrence_starts.push_back(occurrence);
					occurrence_seen[occurrence] = true;
				}
			}
		}
		for (const std::size_t occurrence : occurrence_starts) {
			if (occurrence == current_start) {
				continue;
			}
			bool shape_matches = true;
			bool pitch_exact = true;
			bool chromatic_transposition = true;
			bool diatonic_transposition = true;
			bool have_pitch_offset = false;
			bool have_degree_offset = false;
			int chromatic_offset = 0;
			int degree_offset = 0;
			std::size_t contour_matches = 0U;
			std::size_t contour_count = 0U;
			double rhythm_sum = 0.0;
			std::size_t rhythm_count = 0U;

			for (std::size_t offset = 0U;
				offset < order;
				++offset) {
				const MusicalEvent& current =
					history[current_start + offset];
				const MusicalEvent& earlier =
					history[occurrence + offset];
				if (!event_shape_equal(current, earlier)) {
					shape_matches = false;
					break;
				}
				if (current.type == EventType::Note &&
					current.midi_pitch.has_value() &&
					earlier.midi_pitch.has_value()) {
					const int current_pitch =
						static_cast<int>(*current.midi_pitch);
					const int earlier_pitch =
						static_cast<int>(*earlier.midi_pitch);
					if (current_pitch != earlier_pitch) {
						pitch_exact = false;
					}
					if (!have_pitch_offset) {
						chromatic_offset =
							current_pitch - earlier_pitch;
						have_pitch_offset = true;
					} else if (current_pitch - earlier_pitch !=
						chromatic_offset) {
						chromatic_transposition = false;
					}
					if (offset > 0U) {
						const MusicalEvent& current_prev =
							history[current_start + offset - 1U];
						const MusicalEvent& earlier_prev =
							history[occurrence + offset - 1U];
						if (current_prev.midi_pitch.has_value() &&
							earlier_prev.midi_pitch.has_value()) {
							const int current_interval =
								current_pitch -
								static_cast<int>(
									*current_prev.midi_pitch
								);
							const int earlier_interval =
								earlier_pitch -
								static_cast<int>(
									*earlier_prev.midi_pitch
								);
							if (sign_of(current_interval) ==
								sign_of(earlier_interval)) {
								++contour_matches;
							}
							++contour_count;
						}
					}
					if (tonal.dominant_hypothesis.has_value()) {
						const int current_degree = scale_degree(
							*current.midi_pitch,
							*tonal.dominant_hypothesis
						);
						const int earlier_degree = scale_degree(
							*earlier.midi_pitch,
							*tonal.dominant_hypothesis
						);
						if (current_degree == 0 ||
							earlier_degree == 0) {
							diatonic_transposition = false;
						} else if (!have_degree_offset) {
							degree_offset =
								(current_degree - earlier_degree + 7) % 7;
							have_degree_offset = true;
						} else if (
							(current_degree - earlier_degree + 7) % 7 !=
								degree_offset) {
							diatonic_transposition = false;
						}
					} else {
						diatonic_transposition = false;
					}
				} else if (current.midi_pitch.has_value() !=
					earlier.midi_pitch.has_value()) {
					pitch_exact = false;
					chromatic_transposition = false;
					diatonic_transposition = false;
				}

				if (offset > 0U) {
					rhythm_sum += rhythm_ratio_similarity(
						history[current_start + offset - 1U],
						current,
						history[occurrence + offset - 1U],
						earlier,
						parameters.rhythm_distance_max
					);
					++rhythm_count;
				}
			}
			if (!shape_matches) {
				continue;
			}

			const MusicalEvent& expected =
				history[occurrence + order];
			bool candidate_matches = candidate.type == expected.type;
			if (candidate_matches &&
				candidate.type == EventType::Note &&
				candidate.midi_pitch.has_value() &&
				expected.midi_pitch.has_value()) {
				const int expected_pitch =
					static_cast<int>(*expected.midi_pitch);
				const int current_last_pitch =
					(history.back().midi_pitch.has_value())
						? static_cast<int>(*history.back().midi_pitch)
						: expected_pitch;
				const int earlier_last_pitch =
					(history[occurrence + order - 1U]
						.midi_pitch.has_value())
						? static_cast<int>(
							*history[occurrence + order - 1U]
								.midi_pitch
						)
						: expected_pitch;
				const int pitch_offset =
					current_last_pitch - earlier_last_pitch;
				candidate_matches =
					static_cast<int>(*candidate.midi_pitch) ==
					expected_pitch + pitch_offset;
				if (!candidate_matches &&
					tonal.dominant_hypothesis.has_value() &&
					history.back().midi_pitch.has_value() &&
					history[occurrence + order - 1U]
						.midi_pitch.has_value()) {
					const int expected_degree = scale_degree(
						*expected.midi_pitch,
						*tonal.dominant_hypothesis
					);
					const int current_degree = scale_degree(
						*history.back().midi_pitch,
						*tonal.dominant_hypothesis
					);
					const int candidate_degree = scale_degree(
						*candidate.midi_pitch,
						*tonal.dominant_hypothesis
					);
					const int earlier_degree = scale_degree(
						*history[occurrence + order - 1U]
							.midi_pitch,
						*tonal.dominant_hypothesis
					);
					const int degree_offset =
						(current_degree - earlier_degree + 7) % 7;
					const int unwrapped_degree =
						(expected_degree - 1 + degree_offset) % 7;
					const int target_degree =
						(unwrapped_degree + 7) % 7 + 1;
					candidate_matches =
						expected_degree > 0 &&
						current_degree > 0 &&
						earlier_degree > 0 &&
						candidate_degree == target_degree;
				}
			}
			if (!candidate_matches) {
				continue;
			}

			if (order > 0U) {
				const MusicalEvent& previous_current =
					history.back();
				const MusicalEvent& previous_occurrence =
					history[occurrence + order - 1U];
				const double candidate_rhythm =
					rhythm_ratio_similarity(
						previous_current,
						candidate,
						previous_occurrence,
						expected,
						parameters.rhythm_distance_max
					);
				rhythm_evidence = std::max(
					rhythm_evidence,
					candidate_rhythm
				);
			}

			double recency = 1.0;
			const std::size_t age =
				history.size() - (occurrence + order);
			recency = std::exp(
				-parameters.recency_decay *
				static_cast<double>(age)
			);
			const bool exact_match = pitch_exact;
			const bool chromatic_match =
				chromatic_transposition && have_pitch_offset &&
				chromatic_offset != 0;
			const bool diatonic_match =
				diatonic_transposition &&
				have_degree_offset &&
				degree_offset != 0;
			double family = exact_match || chromatic_match ||
				diatonic_match ? 1.0 : 0.0;
			if (family > motif_evidence) {
				motif_evidence = family * recency;
			}
			if (contour_count > 0U) {
				const double contour =
					static_cast<double>(contour_matches) /
					static_cast<double>(contour_count);
				contour_evidence = std::max(
					contour_evidence,
					contour * recency
				);
			}
			if (rhythm_count > 0U) {
				const double rhythm =
					rhythm_sum / static_cast<double>(rhythm_count);
				rhythm_evidence = std::max(
					rhythm_evidence,
					rhythm * recency
				);
			}
		}
	}

	return clamp_unit(
		parameters.motif_weight * motif_evidence +
		parameters.contour_weight * contour_evidence +
		parameters.rhythmic_pattern_weight * rhythm_evidence
	);
}

struct ScoreBundle {
	std::vector<CandidatePrediction> candidates;
	LayerForecasts forecasts;
	double tension = 0.0;
	double tonal_uncertainty = 1.0;
};

double calculate_tension(
	const MusicalContext& context,
	const TonalState& tonal,
	const EngineParameters& parameters
) {
	const std::vector<const MusicalEvent*> notes =
		sounding_events(context.history);
	if (notes.empty()) {
		return 0.0;
	}
	const MusicalEvent& latest = *notes.back();
	double stability = parameters.gravity.neutral_stability;
	if (latest.midi_pitch.has_value()) {
		stability = 0.0;
		for (const TonalHypothesisProbability& item :
			tonal.distribution) {
			stability += item.probability * scale_stability(
				scale_degree(
					*latest.midi_pitch,
					item.hypothesis
				),
				parameters.gravity
			);
		}
		if (tonal.distribution.empty()) {
			stability = parameters.gravity.neutral_stability;
		}
	}
	const double unresolved = tonal.tendency.active
		? tonal.tendency.strength
		: 0.0;
	int last_interval = 0;
	if (notes.size() >= 2U) {
		last_interval =
			static_cast<int>(*notes.back()->midi_pitch) -
			static_cast<int>(
				*notes[notes.size() - 2U]->midi_pitch
			);
	}
	const int threshold = static_cast<int>(
		parameters.micro.leap_threshold_semitones
	);
	const double displacement = clamp_unit(
		static_cast<double>(std::max(
			0,
			std::abs(last_interval) - threshold +
				static_cast<int>(
					parameters.micro.leap_activation_offset_semitones
				)
		)) / parameters.gravity.leap_displacement_range
	);
	return clamp_unit(
		parameters.gravity.tension_instability_weight *
			(1.0 - clamp_unit(stability)) +
		parameters.gravity.tension_unresolved_weight *
			unresolved +
		parameters.gravity.tension_leap_weight *
			displacement
	);
}

void normalize_probabilities(
	const std::vector<double>& scores,
	double temperature,
	std::vector<double>& probabilities
) {
	probabilities.clear();
	if (scores.empty()) {
		return;
	}
	const double maximum = *std::max_element(
		scores.begin(),
		scores.end()
	);
	double sum = 0.0;
	probabilities.reserve(scores.size());
	for (const double score : scores) {
		const double weight = std::exp(
			(score - maximum) / temperature
		);
		probabilities.push_back(weight);
		sum += weight;
	}
	if (!std::isfinite(sum) || sum <= 0.0) {
		const double uniform =
			1.0 / static_cast<double>(scores.size());
		std::fill(
			probabilities.begin(),
			probabilities.end(),
			uniform
		);
		return;
	}
	for (double& probability : probabilities) {
		probability /= sum;
	}
}

bool event_less(
	const MusicalEvent& left,
	const MusicalEvent& right
) noexcept {
	if (left.type != right.type) {
		return left.type == EventType::Note;
	}
	if (left.midi_pitch != right.midi_pitch) {
		if (!left.midi_pitch.has_value()) {
			return false;
		}
		if (!right.midi_pitch.has_value()) {
			return true;
		}
		return *left.midi_pitch < *right.midi_pitch;
	}
	if (!rational_equal(left.duration, right.duration)) {
		return rational_less(left.duration, right.duration);
	}
	return rational_less(left.onset, right.onset);
}

bool prediction_less(
	const CandidatePrediction& left,
	const CandidatePrediction& right
) noexcept {
	if (left.raw_score != right.raw_score) {
		return left.raw_score > right.raw_score;
	}
	return event_less(left.event, right.event);
}

ScoreBundle score_candidates(
	const MusicalContext& context,
	const EngineParameters& parameters,
	const TonalState& tonal,
	const std::vector<MusicalEvent>& candidates
) {
	ScoreBundle bundle;
	bundle.tonal_uncertainty = tonal.entropy;
	bundle.tension = calculate_tension(
		context,
		tonal,
		parameters
	);
	bundle.candidates.reserve(candidates.size());

	std::vector<double> micro_values;
	std::vector<double> gravity_values;
	std::vector<double> memory_values;
	std::vector<double> combined_values;
	micro_values.reserve(candidates.size());
	gravity_values.reserve(candidates.size());
	memory_values.reserve(candidates.size());
	combined_values.reserve(candidates.size());

	for (const MusicalEvent& event : candidates) {
		CandidatePrediction prediction;
		prediction.event = event;
		prediction.raw_layers.micro = micro_score(
			context,
			event,
			parameters
		);
		prediction.raw_layers.gravity = gravity_score(
			context,
			event,
			tonal,
			parameters
		);
		prediction.raw_layers.memory = memory_score(
			context,
			event,
			tonal,
			parameters.memory
		);
		prediction.contributions.micro =
			context.effective_weights.micro *
			prediction.raw_layers.micro;
		prediction.contributions.gravity =
			context.effective_weights.gravity *
			prediction.raw_layers.gravity;
		prediction.contributions.memory =
			context.effective_weights.memory *
			prediction.raw_layers.memory;
		prediction.raw_score =
			prediction.contributions.micro +
			prediction.contributions.gravity +
			prediction.contributions.memory;

		if (parameters.debug_explanations) {
			prediction.explanations.push_back(
				"Micro: local motion, duration continuity and rest propensity"
			);
			prediction.explanations.push_back(
				"Gravity: key-mode evidence, metric stability and resolution"
			);
			prediction.explanations.push_back(
				"Memory: bounded suffix recurrence, contour and rhythm"
			);
		}

		micro_values.push_back(prediction.raw_layers.micro);
		gravity_values.push_back(prediction.raw_layers.gravity);
		memory_values.push_back(prediction.raw_layers.memory);
		combined_values.push_back(prediction.raw_score);
		bundle.candidates.push_back(std::move(prediction));
	}

	std::vector<double> micro_probabilities;
	std::vector<double> gravity_probabilities;
	std::vector<double> memory_probabilities;
	std::vector<double> combined_probabilities;
	normalize_probabilities(
		micro_values,
		parameters.scoring_temperature,
		micro_probabilities
	);
	normalize_probabilities(
		gravity_values,
		parameters.scoring_temperature,
		gravity_probabilities
	);
	normalize_probabilities(
		memory_values,
		parameters.scoring_temperature,
		memory_probabilities
	);
	normalize_probabilities(
		combined_values,
		parameters.scoring_temperature,
		combined_probabilities
	);

	for (std::size_t index = 0;
		index < bundle.candidates.size();
		++index) {
		bundle.candidates[index].confidence =
			combined_probabilities[index];
		const MusicalEvent& event =
			bundle.candidates[index].event;
		bundle.forecasts.micro.candidates.push_back(
			ForecastCandidate{
				event,
				micro_probabilities[index]
			}
		);
		bundle.forecasts.gravity.candidates.push_back(
			ForecastCandidate{
				event,
				gravity_probabilities[index]
			}
		);
		bundle.forecasts.memory.candidates.push_back(
			ForecastCandidate{
				event,
				memory_probabilities[index]
			}
		);
	}

	std::stable_sort(
		bundle.candidates.begin(),
		bundle.candidates.end(),
		prediction_less
	);
	return bundle;
}

void project_bounded_simplex(
	const std::array<double, 3>& input,
	double minimum,
	double maximum,
	EffectiveLayerWeights& output
) noexcept {
	double lower = -2.0;
	double upper = 2.0;
	for (unsigned iteration = 0U; iteration < 80U; ++iteration) {
		const double middle = (lower + upper) * 0.5;
		double sum = 0.0;
		for (const double value : input) {
			sum += std::clamp(
				value + middle,
				minimum,
				maximum
			);
		}
		if (sum < 1.0) {
			lower = middle;
		} else {
			upper = middle;
		}
	}
	const double shift = (lower + upper) * 0.5;
	output.micro = std::clamp(
		input[0] + shift,
		minimum,
		maximum
	);
	output.gravity = std::clamp(
		input[1] + shift,
		minimum,
		maximum
	);
	output.memory = std::clamp(
		input[2] + shift,
		minimum,
		maximum
	);

	const double sum =
		output.micro + output.gravity + output.memory;
	if (std::isfinite(sum) && sum > 0.0 &&
		std::abs(sum - 1.0) > 1.0e-10) {
		const double correction = 1.0 - sum;
		if (output.micro + correction >= minimum &&
			output.micro + correction <= maximum) {
			output.micro += correction;
		} else if (output.gravity + correction >= minimum &&
			output.gravity + correction <= maximum) {
			output.gravity += correction;
		} else {
			output.memory += correction;
		}
	}
}

EffectiveLayerWeights initial_weights(
	const LayerWeights& base,
	const AdaptationParameters& adaptation
) noexcept {
	const double sum = base.micro + base.gravity + base.memory;
	const std::array<double, 3> normalized{{
		base.micro / sum,
		base.gravity / sum,
		base.memory / sum
	}};
	EffectiveLayerWeights output;
	project_bounded_simplex(
		normalized,
		adaptation.effective_weight_min,
		adaptation.effective_weight_max,
		output
	);
	return output;
}

double forecast_similarity(
	const MusicalEvent& actual,
	const MusicalEvent& forecast,
	const AdaptationParameters& parameters
) noexcept {
	if (actual.type != forecast.type) {
		return 0.0;
	}
	double similarity = 1.0;
	if (actual.type == EventType::Note) {
		if (!actual.midi_pitch.has_value() ||
			!forecast.midi_pitch.has_value()) {
			return 0.0;
		}
		const int difference = std::abs(
			static_cast<int>(*actual.midi_pitch) -
			static_cast<int>(*forecast.midi_pitch)
		);
		similarity *= std::exp(
			-parameters.pitch_surprise_decay *
			static_cast<double>(difference)
		);
	}
	double actual_duration = 0.0;
	double forecast_duration = 0.0;
	if (!rational_to_double(actual.duration, actual_duration) ||
		!rational_to_double(forecast.duration, forecast_duration) ||
		actual_duration <= 0.0 ||
		forecast_duration <= 0.0) {
		return 0.0;
	}
	similarity *= std::exp(
		-parameters.duration_surprise_decay *
		std::abs(std::log2(actual_duration / forecast_duration))
	);
	double actual_onset = 0.0;
	double forecast_onset = 0.0;
	if (!rational_to_double(actual.onset, actual_onset) ||
		!rational_to_double(forecast.onset, forecast_onset)) {
		return 0.0;
	}
	similarity *= std::exp(
		-parameters.onset_surprise_decay *
		std::abs(actual_onset - forecast_onset) /
		parameters.onset_time_scale
	);
	return clamp_unit(similarity);
}

double layer_surprise(
	const MusicalEvent& actual,
	const LayerForecast& forecast,
	const AdaptationParameters& parameters
) noexcept {
	double best = 0.0;
	for (const ForecastCandidate& candidate : forecast.candidates) {
		if (!std::isfinite(candidate.probability) ||
			candidate.probability < 0.0) {
			continue;
		}
		best = std::max(
			best,
			candidate.probability *
				forecast_similarity(
					actual,
					candidate.event,
					parameters
				)
		);
	}
	return clamp_unit(1.0 - best);
}

void append_event(
	MusicalContext& context,
	const MusicalEvent& event,
	const EngineParameters& parameters
) {
	context.history.push_back(event);
	if (context.history.size() >
		static_cast<std::size_t>(
			parameters.memory.max_history_events
		)) {
		const std::size_t excess =
			context.history.size() -
			static_cast<std::size_t>(
				parameters.memory.max_history_events
			);
		context.history.erase(
			context.history.begin(),
			context.history.begin() +
				static_cast<std::ptrdiff_t>(excess)
		);
	}
	context.tonal_state = infer_tonal_state(
		context.history,
		context.meter_hint,
		context.harmonic_hint,
		parameters.gravity
	);
	rebuild_structural_index(context, parameters.memory);
	++context.revision;
}

bool valid_layer_forecast(
	const LayerForecast& forecast
) noexcept {
	if (forecast.candidates.empty()) {
		return false;
	}
	double sum = 0.0;
	for (const ForecastCandidate& candidate : forecast.candidates) {
		if (!is_valid_event(candidate.event) ||
			!std::isfinite(candidate.probability) ||
			candidate.probability < 0.0 ||
			candidate.probability > 1.0) {
			return false;
		}
		sum += candidate.probability;
	}
	return std::isfinite(sum) &&
		std::abs(sum - 1.0) <= 1.0e-7;
}

bool valid_prediction_forecasts(
	const LayerForecasts& forecasts
) noexcept {
	if (!valid_layer_forecast(forecasts.micro) ||
		!valid_layer_forecast(forecasts.gravity) ||
		!valid_layer_forecast(forecasts.memory)) {
		return false;
	}
	const std::size_t candidate_count =
		forecasts.micro.candidates.size();
	if (forecasts.gravity.candidates.size() != candidate_count ||
		forecasts.memory.candidates.size() != candidate_count) {
		return false;
	}
	for (std::size_t index = 0U;
		index < candidate_count;
		++index) {
		const MusicalEvent& event =
			forecasts.micro.candidates[index].event;
		if (!same_predicted_event(
			event,
			forecasts.gravity.candidates[index].event
		) || !same_predicted_event(
			event,
			forecasts.memory.candidates[index].event
		)) {
			return false;
		}
	}
	return true;
}

struct GapBeam {
	MusicalContext context;
	std::vector<MusicalEvent> events;
	Rational elapsed{0, 1};
	double weighted_score = 0.0;
	LayerRawScores raw_layers;
	LayerContributions contributions;
};

bool gap_beam_less(
	const GapBeam& left,
	const GapBeam& right
) noexcept {
	double left_duration = 0.0;
	double right_duration = 0.0;
	rational_to_double(left.elapsed, left_duration);
	rational_to_double(right.elapsed, right_duration);
	const double left_average = left_duration > 0.0
		? left.weighted_score / left_duration
		: 0.0;
	const double right_average = right_duration > 0.0
		? right.weighted_score / right_duration
		: 0.0;
	if (left_average != right_average) {
		return left_average > right_average;
	}
	return std::lexicographical_compare(
		left.events.begin(),
		left.events.end(),
		right.events.begin(),
		right.events.end(),
		event_less
	);
}

double boundary_compatibility(
	const std::vector<MusicalEvent>& before,
	const std::vector<MusicalEvent>& after,
	const InfillParameters& parameters
) noexcept {
	if (before.empty() || after.empty()) {
		return parameters.empty_boundary_score;
	}
	const MusicalEvent& left = before.back();
	const MusicalEvent& right = after.front();
	if (left.type == EventType::Rest ||
		right.type == EventType::Rest) {
		return parameters.rest_boundary_score;
	}
	if (!left.midi_pitch.has_value() ||
		!right.midi_pitch.has_value()) {
		return parameters.empty_boundary_score;
	}
	const int interval = std::abs(
		static_cast<int>(*left.midi_pitch) -
		static_cast<int>(*right.midi_pitch)
	);
	return clamp_unit(std::exp(
		-static_cast<double>(std::max(
			0,
			interval -
				static_cast<int>(
					parameters.preferred_boundary_interval_semitones
				)
		)) / parameters.boundary_interval_decay_semitones
	));
}

} // namespace

PredictionEngine::PredictionEngine(
	const EngineParameters& parameters
) : parameters_(parameters) {
	if (!is_valid_engine_parameters(parameters_)) {
		throw std::invalid_argument("Invalid prediction engine parameters");
	}
	reset();
}

void PredictionEngine::reset() {
	const std::uint64_t next_revision = context_.revision + 1U;
	context_ = MusicalContext{};
	context_.effective_weights = initial_weights(
		parameters_.base_weights,
		parameters_.adaptation
	);
	context_.last_surprise = LayerSurprise{};
	context_.has_last_surprise = false;
	context_.revision = next_revision;
}

bool PredictionEngine::set_meter_hint(
	const std::optional<MeterHint>& hint
) {
	if (hint.has_value() && !is_valid_meter_hint(*hint)) {
		return false;
	}
	context_.meter_hint = hint;
	context_.tonal_state = infer_tonal_state(
		context_.history,
		context_.meter_hint,
		context_.harmonic_hint,
		parameters_.gravity
	);
	++context_.revision;
	return true;
}

bool PredictionEngine::set_harmonic_hint(
	const std::optional<HarmonicHint>& hint
) {
	if (hint.has_value() && !is_valid_harmonic_hint(*hint)) {
		return false;
	}
	context_.harmonic_hint = hint;
	context_.tonal_state = infer_tonal_state(
		context_.history,
		context_.meter_hint,
		context_.harmonic_hint,
		parameters_.gravity
	);
	++context_.revision;
	return true;
}

bool PredictionEngine::observe(const MusicalEvent& event) {
	if (!context_.history.empty() || !is_valid_event(event)) {
		return false;
	}
	append_event(context_, event, parameters_);
	return true;
}

bool PredictionEngine::observe(
	const MusicalEvent& actual_event,
	const PredictionResult& previous_prediction
) {
	if (!is_valid_event(actual_event) ||
		context_.history.empty() ||
		previous_prediction.context_revision != context_.revision ||
		!valid_prediction_forecasts(
			previous_prediction.layer_forecasts
		)) {
		return false;
	}

	LayerSurprise surprise;
	surprise.micro = layer_surprise(
		actual_event,
		previous_prediction.layer_forecasts.micro,
		parameters_.adaptation
	);
	surprise.gravity = layer_surprise(
		actual_event,
		previous_prediction.layer_forecasts.gravity,
		parameters_.adaptation
	);
	surprise.memory = layer_surprise(
		actual_event,
		previous_prediction.layer_forecasts.memory,
		parameters_.adaptation
	);
	surprise.aggregate = (
		surprise.micro +
		surprise.gravity +
		surprise.memory
	) / 3.0;

	const AdaptationParameters& adaptation =
		parameters_.adaptation;
	const auto update_target = [&adaptation](double surprise_value) {
		return adaptation.effective_weight_min +
			(adaptation.effective_weight_max -
				adaptation.effective_weight_min) *
			(1.0 - surprise_value);
	};
	const double rate = adaptation.adaptation_rate;
	const std::array<double, 3> proposed{{
		(1.0 - rate) * context_.effective_weights.micro +
			rate * update_target(surprise.micro),
		(1.0 - rate) * context_.effective_weights.gravity +
			rate * update_target(surprise.gravity),
		(1.0 - rate) * context_.effective_weights.memory +
			rate * update_target(surprise.memory)
	}};
	project_bounded_simplex(
		proposed,
		adaptation.effective_weight_min,
		adaptation.effective_weight_max,
		context_.effective_weights
	);
	context_.last_surprise = surprise;
	context_.has_last_surprise = true;
	append_event(context_, actual_event, parameters_);
	return true;
}

PredictionResult PredictionEngine::predict_next() const {
	PredictionResult result;
	result.context_revision = context_.revision;
	result.effective_weights = context_.effective_weights;
	result.last_surprise = context_.last_surprise;
	result.has_last_surprise = context_.has_last_surprise;
	if (context_.history.empty()) {
		result.tonal_uncertainty = context_.tonal_state.entropy;
		return result;
	}

	const Rational onset = next_onset_of(context_.history);
	CandidateGenerator generator(parameters_.candidates);
	const CandidateGenerationResult generated =
		generator.generate_next(context_, onset);
	const TonalState tonal = infer_tonal_state(
		context_.history,
		context_.meter_hint,
		context_.harmonic_hint,
		parameters_.gravity
	);
	const ScoreBundle scored = score_candidates(
		context_,
		parameters_,
		tonal,
		generated.candidates
	);
	result.layer_forecasts = scored.forecasts;
	result.tension = scored.tension;
	result.tonal_uncertainty = scored.tonal_uncertainty;
	result.candidates.reserve(std::min<std::size_t>(
		scored.candidates.size(),
		static_cast<std::size_t>(parameters_.top_k)
	));
	for (std::size_t index = 0U;
		index < scored.candidates.size() &&
			index < static_cast<std::size_t>(parameters_.top_k);
		++index) {
		result.candidates.push_back(scored.candidates[index]);
	}
	return result;
}

GapPredictionResult PredictionEngine::predict_gap(
	const std::vector<MusicalEvent>& left_context,
	const std::vector<MusicalEvent>& right_context,
	Rational exact_budget,
	Rational gap_onset
) const {
	GapPredictionResult result;
	if (!is_positive_rational(exact_budget) ||
		!is_canonical_rational(gap_onset) ||
		gap_onset.num < 0) {
		return result;
	}
	for (const MusicalEvent& event : left_context) {
		if (!is_valid_event(event)) {
			return result;
		}
	}
	for (const MusicalEvent& event : right_context) {
		if (!is_valid_event(event)) {
			return result;
		}
	}

	MusicalContext initial = context_;
	initial.history = left_context;
	initial.tonal_state = infer_tonal_state(
		initial.history,
		initial.meter_hint,
		initial.harmonic_hint,
		parameters_.gravity
	);
	rebuild_structural_index(initial, parameters_.memory);

	std::vector<GapBeam> beam;
	GapBeam first;
	first.context = std::move(initial);
	beam.push_back(std::move(first));
	std::vector<GapCandidatePrediction> completed;

	for (unsigned step = 0U;
		step < parameters_.infill.max_missing_events &&
			!beam.empty();
		++step) {
		std::vector<GapBeam> next_beam;
		for (const GapBeam& partial : beam) {
			Rational remaining;
			if (!checked_subtract(
				exact_budget,
				partial.elapsed,
				remaining
			)) {
				continue;
			}
			if (remaining.num == 0) {
				continue;
			}
			Rational onset;
			if (!checked_add(gap_onset, partial.elapsed, onset)) {
				continue;
			}

			CandidateGenerator generator(parameters_.candidates);
			CandidateGenerationResult generated =
				generator.generate_next(partial.context, onset);
			const TonalState tonal = infer_tonal_state(
				partial.context.history,
				partial.context.meter_hint,
				partial.context.harmonic_hint,
				parameters_.gravity
			);
			const ScoreBundle scored = score_candidates(
				partial.context,
				parameters_,
				tonal,
				generated.candidates
			);

			unsigned step_candidate_count = 0U;
			for (const CandidatePrediction& prediction :
				scored.candidates) {
				if (step_candidate_count >=
					parameters_.infill.max_candidates_per_step) {
					result.search_truncated = true;
					break;
				}
				++step_candidate_count;
				int duration_comparison = 0;
				if (!rational_compare(
					prediction.event.duration,
					remaining,
					duration_comparison
				) || duration_comparison > 0) {
					continue;
				}

				GapBeam extended = partial;
				extended.events.push_back(prediction.event);
				Rational next_elapsed;
				if (!checked_add(
					partial.elapsed,
					prediction.event.duration,
					next_elapsed
				)) {
					continue;
				}
				extended.elapsed = next_elapsed;

				double event_duration = 0.0;
				if (!rational_to_double(
					prediction.event.duration,
					event_duration
				)) {
					continue;
				}
				extended.weighted_score +=
					event_duration * prediction.raw_score;
				extended.raw_layers.micro +=
					event_duration * prediction.raw_layers.micro;
				extended.raw_layers.gravity +=
					event_duration * prediction.raw_layers.gravity;
				extended.raw_layers.memory +=
					event_duration * prediction.raw_layers.memory;
				extended.contributions.micro +=
					event_duration * prediction.contributions.micro;
				extended.contributions.gravity +=
					event_duration * prediction.contributions.gravity;
				extended.contributions.memory +=
					event_duration * prediction.contributions.memory;
				append_event(
					extended.context,
					prediction.event,
					parameters_
				);

				if (rational_equal(extended.elapsed, exact_budget)) {
					double budget_value = 0.0;
					if (!rational_to_double(
						exact_budget,
						budget_value
					) || budget_value <= 0.0) {
						continue;
					}
					GapCandidatePrediction candidate;
					candidate.events = std::move(extended.events);
					candidate.total_duration = exact_budget;
					candidate.raw_layers.micro =
						extended.raw_layers.micro / budget_value;
					candidate.raw_layers.gravity =
						extended.raw_layers.gravity / budget_value;
					candidate.raw_layers.memory =
						extended.raw_layers.memory / budget_value;
					candidate.contributions.micro =
						extended.contributions.micro / budget_value;
					candidate.contributions.gravity =
						extended.contributions.gravity / budget_value;
					candidate.contributions.memory =
						extended.contributions.memory / budget_value;
					candidate.left_boundary_score =
						boundary_compatibility(
							left_context,
							candidate.events,
							parameters_.infill
						);
					candidate.right_boundary_score =
						boundary_compatibility(
							candidate.events,
							right_context,
							parameters_.infill
						);
					const double boundary_weight_sum =
						parameters_.infill.left_boundary_weight +
						parameters_.infill.right_boundary_weight;
					candidate.boundary_contribution =
						parameters_.infill.left_boundary_weight *
							candidate.left_boundary_score +
						parameters_.infill.right_boundary_weight *
							candidate.right_boundary_score;
					if (boundary_weight_sum > 0.0) {
						candidate.boundary_contribution /=
							boundary_weight_sum;
					}
					candidate.raw_score =
						candidate.contributions.micro +
						candidate.contributions.gravity +
						candidate.contributions.memory +
						candidate.boundary_contribution;
					completed.push_back(std::move(candidate));
				} else {
					int budget_comparison = 0;
					if (rational_compare(
						extended.elapsed,
						exact_budget,
						budget_comparison
					) && budget_comparison < 0) {
						next_beam.push_back(std::move(extended));
					}
				}
			}
			if (next_beam.size() >
				static_cast<std::size_t>(
					parameters_.infill.beam_width
				) * parameters_.infill.max_candidates_per_step) {
				result.search_truncated = true;
				break;
			}
		}

		std::stable_sort(
			next_beam.begin(),
			next_beam.end(),
			gap_beam_less
		);
		if (next_beam.size() >
			static_cast<std::size_t>(parameters_.infill.beam_width)) {
			next_beam.resize(
				static_cast<std::size_t>(
					parameters_.infill.beam_width
				)
			);
			result.search_truncated = true;
		}
		beam = std::move(next_beam);
	}

	std::stable_sort(
		completed.begin(),
		completed.end(),
		[](const GapCandidatePrediction& left,
			const GapCandidatePrediction& right) {
			if (left.raw_score != right.raw_score) {
				return left.raw_score > right.raw_score;
			}
			return std::lexicographical_compare(
				left.events.begin(),
				left.events.end(),
				right.events.begin(),
				right.events.end(),
				event_less
			);
		}
	);
	if (completed.size() >
		static_cast<std::size_t>(parameters_.top_k)) {
		completed.resize(static_cast<std::size_t>(parameters_.top_k));
	}
	if (!completed.empty()) {
		std::vector<double> scores;
		scores.reserve(completed.size());
		for (const GapCandidatePrediction& candidate : completed) {
			scores.push_back(candidate.raw_score);
		}
		std::vector<double> probabilities;
		normalize_probabilities(
			scores,
			parameters_.scoring_temperature,
			probabilities
		);
		for (std::size_t index = 0U;
			index < completed.size();
			++index) {
			completed[index].confidence = probabilities[index];
		}
		result.exact_budget_satisfied = true;
	}
	result.candidates = std::move(completed);
	return result;
}

const MusicalContext& PredictionEngine::context() const noexcept {
	return context_;
}

} // namespace prediction
