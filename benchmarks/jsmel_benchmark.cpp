#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "prediction/engine.hpp"

namespace {

using prediction::EngineParameters;
using prediction::EventType;
using prediction::ForecastCandidate;
using prediction::GapCandidatePrediction;
using prediction::LayerForecast;
using prediction::MusicalEvent;
using prediction::PredictionEngine;
using prediction::PredictionResult;
using prediction::Rational;

constexpr std::uint64_t split_modulus = 5U;
constexpr std::uint64_t test_fold = 0U;
constexpr std::size_t duration_vocabulary_limit = 8U;
constexpr std::size_t ablation_song_limit = 12U;
constexpr std::size_t infill_song_limit = 12U;
constexpr double probability_floor = 1.0e-12;

struct Melody {
	std::string id;
	std::vector<MusicalEvent> events;
};

struct DatasetInventory {
	std::uint64_t record_declared = 547U;
	std::uint64_t pitch_files_found = 0U;
	std::uint64_t duration_files_found = 0U;
	std::uint64_t complete_pairs_available = 0U;
	std::uint64_t missing_pitch_pairs = 0U;
	std::uint64_t missing_duration_pairs = 0U;
	std::uint64_t archives_verified = 0U;
};

bool same_sequence(
	const std::vector<MusicalEvent>& left,
	const std::vector<MusicalEvent>& right
);

struct RankResult {
	std::size_t rank = 0U;
	double probability = 0.0;
	bool covered = false;
};

struct LayerMetrics {
	std::uint64_t samples = 0U;
	std::uint64_t covered = 0U;
	std::uint64_t hit_at_1 = 0U;
	std::uint64_t hit_at_5 = 0U;
	double reciprocal_rank_sum = 0.0;
	double negative_log_likelihood_sum = 0.0;

	void add(const RankResult& result) {
		++samples;
		if (result.covered) {
			++covered;
			negative_log_likelihood_sum -= std::log(
				std::max(probability_floor, result.probability)
			);
			if (result.rank == 1U) {
				++hit_at_1;
			}
			if (result.rank <= 5U) {
				++hit_at_5;
			}
			reciprocal_rank_sum +=
				1.0 / static_cast<double>(result.rank);
		} else {
			negative_log_likelihood_sum -=
				std::log(probability_floor);
		}
	}
};

struct CombinedMetrics {
	std::uint64_t samples = 0U;
	std::uint64_t candidate_covered = 0U;
	std::uint64_t hit_at_1 = 0U;
	std::uint64_t hit_at_5 = 0U;
	std::uint64_t pitch_samples = 0U;
	std::uint64_t pitch_hit_at_1 = 0U;
	std::uint64_t pitch_hit_at_5 = 0U;
	std::uint64_t duration_hit_at_1 = 0U;
	double reciprocal_rank_at_5_sum = 0.0;

	void add(
		const PredictionResult& forecast,
		const MusicalEvent& actual,
		bool candidate_is_covered
	) {
		++samples;
		if (candidate_is_covered) {
			++candidate_covered;
		}

		std::size_t rank = 0U;
		for (std::size_t index = 0U;
			index < forecast.candidates.size();
			++index) {
			if (prediction::same_predicted_event(
				forecast.candidates[index].event,
				actual
			)) {
				rank = index + 1U;
				break;
			}
		}

		if (rank == 1U) {
			++hit_at_1;
		}
		if (rank > 0U && rank <= 5U) {
			++hit_at_5;
			reciprocal_rank_at_5_sum +=
				1.0 / static_cast<double>(rank);
		}

		if (!forecast.candidates.empty()) {
			const MusicalEvent& first =
				forecast.candidates.front().event;
			if (actual.type == EventType::Note) {
				++pitch_samples;
				if (first.type == EventType::Note &&
					first.midi_pitch == actual.midi_pitch) {
					++pitch_hit_at_1;
				}
				for (std::size_t index = 0U;
					index < forecast.candidates.size() &&
						index < 5U;
					++index) {
					const MusicalEvent& candidate =
						forecast.candidates[index].event;
					if (candidate.type == EventType::Note &&
						candidate.midi_pitch == actual.midi_pitch) {
						++pitch_hit_at_5;
						break;
					}
				}
			}
			if (prediction::rational_equal(
				first.duration,
				actual.duration
			)) {
				++duration_hit_at_1;
			}
		}
	}
};

struct InfillMetrics {
	std::uint64_t attempted = 0U;
	std::uint64_t exact_budget_satisfied = 0U;
	std::uint64_t search_truncated = 0U;
	std::uint64_t exact_sequence_hit_at_1 = 0U;
	std::uint64_t exact_sequence_hit_at_5 = 0U;
	std::uint64_t total_hidden_events = 0U;

	void add(
		const prediction::GapPredictionResult& result,
		const std::vector<MusicalEvent>& actual
	) {
		++attempted;
		total_hidden_events +=
			static_cast<std::uint64_t>(actual.size());
		if (result.exact_budget_satisfied) {
			++exact_budget_satisfied;
		}
		if (result.search_truncated) {
			++search_truncated;
		}
		for (std::size_t index = 0U;
			index < result.candidates.size();
			++index) {
			if (same_sequence(result.candidates[index].events, actual)) {
				if (index == 0U) {
					++exact_sequence_hit_at_1;
				}
				++exact_sequence_hit_at_5;
				break;
			}
		}
	}
};

std::string lowercase_ascii(std::string value) {
	for (char& character : value) {
		character = static_cast<char>(
			std::tolower(static_cast<unsigned char>(character))
		);
	}
	return value;
}

std::uint64_t fnv1a(const std::string& value) noexcept {
	std::uint64_t hash = 14695981039346656037ULL;
	for (const char raw_character : value) {
		const unsigned char character =
			static_cast<unsigned char>(raw_character);
		hash ^= static_cast<std::uint64_t>(character);
		hash *= 1099511628211ULL;
	}
	return hash;
}

bool parse_unsigned(
	const std::string& text,
	std::size_t& position,
	std::int64_t& value
) {
	if (position >= text.size() ||
		!std::isdigit(static_cast<unsigned char>(text[position]))) {
		return false;
	}
	std::int64_t parsed = 0;
	while (position < text.size() &&
		std::isdigit(static_cast<unsigned char>(text[position]))) {
		const int digit = text[position] - '0';
		std::int64_t multiplied = 0;
		if (!prediction::checked_multiply_int64(parsed, 10, multiplied) ||
			!prediction::checked_add_int64(
				multiplied,
				static_cast<std::int64_t>(digit),
				parsed
			)) {
			return false;
		}
		++position;
	}
	value = parsed;
	return true;
}

bool parse_duration_token(
	const std::string& token,
	Rational& duration
) {
	if (token.empty()) {
		return false;
	}

	const std::size_t slash = token.find('/');
	if (slash != std::string::npos) {
		std::size_t numerator_position = 0U;
		std::size_t denominator_position = slash + 1U;
		std::int64_t numerator = 0;
		std::int64_t denominator = 0;
		if (!parse_unsigned(
			token.substr(0U, slash),
			numerator_position,
			numerator
		) || numerator_position != slash ||
			!parse_unsigned(
				token,
				denominator_position,
				denominator
			) || denominator_position != token.size() ||
			numerator <= 0 ||
			denominator <= 0) {
			return false;
		}
		return prediction::make_rational(
			numerator,
			denominator,
			duration
		);
	}

	std::size_t position = 0U;
	std::int64_t whole = 0;
	if (!parse_unsigned(token, position, whole)) {
		return false;
	}

	std::int64_t numerator = whole;
	std::int64_t denominator = 1;
	if (position < token.size() && token[position] == '.') {
		++position;
		const std::size_t fractional_start = position;
		std::int64_t fractional = 0;
		while (position < token.size() &&
			std::isdigit(static_cast<unsigned char>(token[position]))) {
			if (position - fractional_start >= 9U) {
				return false;
			}
			const int digit = token[position] - '0';
			std::int64_t multiplied = 0;
			if (!prediction::checked_multiply_int64(
				fractional,
				10,
				multiplied
			) || !prediction::checked_add_int64(
				multiplied,
				static_cast<std::int64_t>(digit),
				fractional
			) || !prediction::checked_multiply_int64(
				denominator,
				10,
				denominator
			)) {
				return false;
			}
			++position;
		}
		if (position == fractional_start) {
			return false;
		}
		std::int64_t whole_scaled = 0;
		if (!prediction::checked_multiply_int64(
			whole,
			denominator,
			whole_scaled
		) || !prediction::checked_add_int64(
			whole_scaled,
			fractional,
			numerator
		)) {
			return false;
		}
	}

	if (position != token.size() || numerator <= 0) {
		return false;
	}
	return prediction::make_rational(
		numerator,
		denominator,
		duration
	);
}

bool parse_pitch_token(
	const std::string& token,
	std::optional<std::int16_t>& pitch
) {
	std::string lower;
	lower.reserve(token.size());
	for (const char raw_character : token) {
		const unsigned char character =
			static_cast<unsigned char>(raw_character);
		lower.push_back(static_cast<char>(std::tolower(character)));
	}
	if (lower == "rest" || lower == "r") {
		pitch.reset();
		return true;
	}
	if (token.size() < 2U) {
		return false;
	}

	const char letter = static_cast<char>(
		std::toupper(static_cast<unsigned char>(token[0]))
	);
	int pitch_class = 0;
	switch (letter) {
		case 'C': pitch_class = 0; break;
		case 'D': pitch_class = 2; break;
		case 'E': pitch_class = 4; break;
		case 'F': pitch_class = 5; break;
		case 'G': pitch_class = 7; break;
		case 'A': pitch_class = 9; break;
		case 'B': pitch_class = 11; break;
		default: return false;
	}

	std::size_t position = 1U;
	if (position < token.size() &&
		(token[position] == '#' || token[position] == 'b')) {
		pitch_class += token[position] == '#' ? 1 : -1;
		++position;
	}
	if (position >= token.size()) {
		return false;
	}

	bool negative_octave = false;
	if (token[position] == '-') {
		negative_octave = true;
		++position;
	}
	std::int64_t octave = 0;
	if (!parse_unsigned(token, position, octave) ||
		position != token.size()) {
		return false;
	}
	if (negative_octave) {
		octave = -octave;
	}

	std::int64_t midi = 0;
	if (!prediction::checked_add_int64(octave, 1, midi) ||
		!prediction::checked_multiply_int64(midi, 12, midi) ||
		!prediction::checked_add_int64(
			midi,
			static_cast<std::int64_t>(pitch_class),
			midi
		)) {
		return false;
	}
	if (midi < 0 || midi > 127) {
		return false;
	}
	pitch = static_cast<std::int16_t>(midi);
	return true;
}

std::vector<std::string> read_tokens(
	const std::filesystem::path& path
) {
	std::ifstream input(path);
	if (!input) {
		return {};
	}
	std::ostringstream buffer;
	buffer << input.rdbuf();
	std::string content = buffer.str();
	for (char& character : content) {
		if (character == ',' ||
			character == ';' ||
			character == '|' ||
			character == '[' ||
			character == ']' ||
			character == '(' ||
			character == ')' ||
			character == '\r' ||
			character == '\n' ||
			character == '\t') {
			character = ' ';
		}
	}
	std::istringstream stream(content);
	std::vector<std::string> tokens;
	std::string token;
	while (stream >> token) {
		if (!token.empty()) {
			tokens.push_back(token);
		}
	}
	if (!tokens.empty() &&
		tokens.front().size() >= 3U &&
		static_cast<unsigned char>(tokens.front()[0]) == 0xEFU &&
		static_cast<unsigned char>(tokens.front()[1]) == 0xBBU &&
		static_cast<unsigned char>(tokens.front()[2]) == 0xBFU) {
		tokens.front().erase(0U, 3U);
	}
	return tokens;
}

bool read_melody(
	const std::filesystem::path& pitch_path,
	Melody& melody
) {
	const std::string pitch_filename =
		pitch_path.filename().string();
	const std::string normalized_filename =
		lowercase_ascii(pitch_filename);
	if (normalized_filename.size() < 7U ||
		normalized_filename.rfind("p_", 0U) != 0U ||
		pitch_path.extension().empty() ||
		lowercase_ascii(pitch_path.extension().string()) != ".txt") {
		return false;
	}
	const std::string identifier =
		pitch_path.stem().string().substr(2U);
	const std::string expected_duration_name =
		"d_" + lowercase_ascii(identifier) + ".txt";
	std::filesystem::path duration_path;
	for (const auto& sibling :
		std::filesystem::directory_iterator(pitch_path.parent_path())) {
		if (sibling.is_regular_file() &&
			lowercase_ascii(sibling.path().filename().string()) ==
				expected_duration_name) {
			duration_path = sibling.path();
			break;
		}
	}
	if (duration_path.empty()) {
		return false;
	}
	const std::vector<std::string> pitches =
		read_tokens(pitch_path);
	const std::vector<std::string> durations =
		read_tokens(duration_path);
	if (pitches.size() != durations.size() ||
		pitches.size() < 8U ||
		pitches.size() > 2000U) {
		return false;
	}

	melody.id = identifier;
	melody.events.clear();
	melody.events.reserve(pitches.size());
	Rational onset{0, 1};
	for (std::size_t index = 0U; index < pitches.size(); ++index) {
		std::optional<std::int16_t> midi_pitch;
		Rational duration;
		if (!parse_pitch_token(pitches[index], midi_pitch) ||
			!parse_duration_token(durations[index], duration)) {
			return false;
		}

		MusicalEvent event;
		event.type = midi_pitch.has_value()
			? EventType::Note
			: EventType::Rest;
		event.midi_pitch = midi_pitch;
		event.onset = onset;
		event.duration = duration;
		event.velocity = static_cast<std::uint8_t>(
			midi_pitch.has_value() ? 80U : 0U
		);
		if (!prediction::is_valid_event(event)) {
			return false;
		}
		melody.events.push_back(event);
		if (!prediction::checked_add(onset, duration, onset)) {
			return false;
		}
	}
	return true;
}

std::vector<Melody> load_melodies(
	const std::filesystem::path& root,
	std::uint64_t& rejected_files
) {
	std::vector<std::filesystem::path> pitch_files;
	for (const auto& entry :
		std::filesystem::recursive_directory_iterator(root)) {
		if (!entry.is_regular_file()) {
			continue;
		}
		const std::string filename =
			lowercase_ascii(entry.path().filename().string());
		const std::string extension =
			lowercase_ascii(entry.path().extension().string());
		if (filename.rfind("p_", 0U) == 0U &&
			extension == ".txt") {
			pitch_files.push_back(entry.path());
		}
	}
	std::sort(pitch_files.begin(), pitch_files.end());

	std::vector<Melody> melodies;
	for (const auto& path : pitch_files) {
		Melody melody;
		if (read_melody(path, melody)) {
			melodies.push_back(std::move(melody));
		} else {
			++rejected_files;
		}
	}
	return melodies;
}

bool same_sequence(
	const std::vector<MusicalEvent>& left,
	const std::vector<MusicalEvent>& right
) {
	if (left.size() != right.size()) {
		return false;
	}
	for (std::size_t index = 0U; index < left.size(); ++index) {
		if (!prediction::same_predicted_event(
			left[index],
			right[index]
		)) {
			return false;
		}
	}
	return true;
}

RankResult rank_in_layer(
	const LayerForecast& forecast,
	const MusicalEvent& actual
) {
	RankResult result;
	for (const ForecastCandidate& candidate : forecast.candidates) {
		if (prediction::same_predicted_event(
			candidate.event,
			actual
		)) {
			result.covered = true;
			result.probability = candidate.probability;
			break;
		}
	}
	if (!result.covered) {
		return result;
	}

	result.rank = 1U;
	for (const ForecastCandidate& candidate : forecast.candidates) {
		if (candidate.probability >
			result.probability + 1.0e-15) {
			++result.rank;
		}
	}
	return result;
}

EngineParameters make_parameters(
	const std::vector<Rational>& durations,
	std::int16_t minimum_pitch,
	std::int16_t maximum_pitch,
	const std::string& variant
) {
	EngineParameters parameters;
	parameters.top_k = 5U;
	parameters.debug_explanations = false;

	parameters.candidates.midi_min = minimum_pitch;
	parameters.candidates.midi_max = maximum_pitch;
	parameters.candidates.fallback_pitch = static_cast<std::int16_t>(
		(static_cast<int>(minimum_pitch) +
			static_cast<int>(maximum_pitch)) / 2
	);
	parameters.candidates.pitch_window_below = 12U;
	parameters.candidates.pitch_window_above = 12U;
	parameters.candidates.duration_vocabulary = durations;
	parameters.candidates.max_pitch_candidates = 12U;
	parameters.candidates.max_event_candidates = 128U;
	parameters.candidates.rest_candidate_fraction = 0.25;

	parameters.memory.max_history_events = 96U;
	parameters.memory.max_motif_order = 4U;
	parameters.memory.max_occurrences_per_node = 16U;
	parameters.memory.max_suffix_nodes = 4096U;

	parameters.infill.beam_width = 8U;
	parameters.infill.max_missing_events = 3U;
	parameters.infill.max_candidates_per_step = 8U;

	if (variant == "full-adaptive" ||
		variant == "full-adaptive-subset") {
		// Keep repository defaults, including online adaptation.
	} else {
		parameters.adaptation.adaptation_rate = 0.0;
		parameters.adaptation.effective_weight_min = 0.0;
		parameters.adaptation.effective_weight_max = 1.0;
		if (variant == "no-micro") {
			parameters.base_weights.micro = 0.0;
			parameters.base_weights.gravity = 1.0;
			parameters.base_weights.memory = 1.0;
		} else if (variant == "no-gravity") {
			parameters.base_weights.micro = 1.0;
			parameters.base_weights.gravity = 0.0;
			parameters.base_weights.memory = 1.0;
		} else if (variant == "no-memory") {
			parameters.base_weights.micro = 1.0;
			parameters.base_weights.gravity = 1.0;
			parameters.base_weights.memory = 0.0;
		}
	}
	return parameters;
}

void evaluate_online(
	const std::vector<Melody>& melodies,
	const EngineParameters& parameters,
	CombinedMetrics& combined,
	std::array<LayerMetrics, 3>* layer_metrics
) {
	for (const Melody& melody : melodies) {
		if (melody.events.size() < 2U) {
			continue;
		}
		PredictionEngine engine(parameters);
		if (!engine.observe(melody.events.front())) {
			continue;
		}

		std::cout << "prequential melody " << melody.id
			<< " (" << melody.events.size() << " events)\n"
			<< std::flush;
		for (std::size_t index = 1U;
			index < melody.events.size();
			++index) {
			const PredictionResult forecast = engine.predict_next();
			const MusicalEvent& actual = melody.events[index];
			const RankResult micro = rank_in_layer(
				forecast.layer_forecasts.micro,
				actual
			);
			const RankResult gravity = rank_in_layer(
				forecast.layer_forecasts.gravity,
				actual
			);
			const RankResult memory = rank_in_layer(
				forecast.layer_forecasts.memory,
				actual
			);
			combined.add(
				forecast,
				actual,
				micro.covered || gravity.covered || memory.covered
			);
			if (layer_metrics != nullptr) {
				(*layer_metrics)[0].add(micro);
				(*layer_metrics)[1].add(gravity);
				(*layer_metrics)[2].add(memory);
			}
			if (!engine.observe(actual, forecast)) {
				throw std::runtime_error(
					"Prediction receipt rejected during sequential evaluation"
				);
			}
		}
	}
}

InfillMetrics evaluate_infill(
	const std::vector<Melody>& melodies,
	const EngineParameters& parameters,
	std::size_t song_limit
) {
	InfillMetrics metrics;
	PredictionEngine engine(parameters);
	std::size_t attempted_songs = 0U;
	for (const Melody& melody : melodies) {
		if (attempted_songs >= song_limit) {
			break;
		}
		if (melody.events.size() < 8U) {
			continue;
		}
		const std::size_t gap_length = 1U +
			static_cast<std::size_t>(fnv1a(melody.id) % 3U);
		if (melody.events.size() <= gap_length + 5U) {
			continue;
		}

		const std::uint64_t hash = fnv1a(melody.id + ":gap");
		const std::size_t start_range =
			melody.events.size() - gap_length - 4U;
		const std::size_t start =
			4U + static_cast<std::size_t>(
				hash % static_cast<std::uint64_t>(start_range)
			);

		std::vector<MusicalEvent> left(
			melody.events.begin(),
			melody.events.begin() +
				static_cast<std::ptrdiff_t>(start)
		);
		std::vector<MusicalEvent> right(
			melody.events.begin() +
				static_cast<std::ptrdiff_t>(start + gap_length),
			melody.events.end()
		);
		std::vector<MusicalEvent> actual(
			melody.events.begin() +
				static_cast<std::ptrdiff_t>(start),
			melody.events.begin() +
				static_cast<std::ptrdiff_t>(start + gap_length)
		);

		Rational budget{0, 1};
		for (const MusicalEvent& event : actual) {
			if (!prediction::checked_add(
				budget,
				event.duration,
				budget
			)) {
				budget = Rational{0, 1};
				break;
			}
		}
		if (!prediction::is_positive_rational(budget)) {
			continue;
		}

		const prediction::GapPredictionResult result =
			engine.predict_gap(
				left,
				right,
				budget,
				actual.front().onset
			);
		metrics.add(result, actual);
		++attempted_songs;
	}
	return metrics;
}

void print_rate(
	std::ostream& output,
	std::uint64_t numerator,
	std::uint64_t denominator
) {
	output << std::fixed << std::setprecision(4)
		<< (denominator == 0U
			? 0.0
			: static_cast<double>(numerator) /
				static_cast<double>(denominator));
}

void print_layer_metrics(
	std::ostream& output,
	const std::string& name,
	const LayerMetrics& metrics
) {
	output << "| " << name << " | " << metrics.samples << " | ";
	print_rate(output, metrics.covered, metrics.samples);
	output << " | ";
	print_rate(output, metrics.hit_at_1, metrics.samples);
	output << " | ";
	print_rate(output, metrics.hit_at_5, metrics.samples);
	output << " | "
		<< std::fixed << std::setprecision(4)
		<< (metrics.samples == 0U
			? 0.0
			: metrics.reciprocal_rank_sum /
				static_cast<double>(metrics.samples))
		<< " | "
		<< (metrics.samples == 0U
			? 0.0
			: metrics.negative_log_likelihood_sum /
				static_cast<double>(metrics.samples))
		<< " |\n";
}

void print_combined_metrics(
	std::ostream& output,
	const std::string& name,
	const CombinedMetrics& metrics
) {
	output << "| " << name << " | " << metrics.samples << " | ";
	print_rate(output, metrics.candidate_covered, metrics.samples);
	output << " | ";
	print_rate(output, metrics.hit_at_1, metrics.samples);
	output << " | ";
	print_rate(output, metrics.hit_at_5, metrics.samples);
	output << " | "
		<< std::fixed << std::setprecision(4)
		<< (metrics.samples == 0U
			? 0.0
			: metrics.reciprocal_rank_at_5_sum /
				static_cast<double>(metrics.samples))
		<< " | ";
	print_rate(output, metrics.pitch_hit_at_1, metrics.pitch_samples);
	output << " | ";
	print_rate(output, metrics.pitch_hit_at_5, metrics.pitch_samples);
	output << " | ";
	print_rate(output, metrics.duration_hit_at_1, metrics.samples);
	output << " |\n";
}

void write_markdown_report(
	const std::filesystem::path& output_path,
	std::size_t all_songs,
	std::size_t train_songs,
	std::size_t test_songs,
	std::uint64_t rejected_files,
	const DatasetInventory& inventory,
	std::size_t train_events,
	std::size_t test_events,
	const std::vector<Rational>& duration_vocabulary,
	std::int16_t minimum_pitch,
	std::int16_t maximum_pitch,
	const CombinedMetrics& full_metrics,
	const std::array<LayerMetrics, 3>& layer_metrics,
	const std::vector<std::pair<std::string, CombinedMetrics>>& ablations,
	const InfillMetrics& infill_metrics
) {
	std::ofstream output(output_path);
	if (!output) {
		throw std::runtime_error("Could not write Markdown report");
	}
	output << "# JSMel symbolic melody benchmark\n\n";
	output << "**Dataset:** JSMel public-domain melody subset, v2, Zenodo record 20078158  \n";
	output << "**DOI:** https://doi.org/10.5281/zenodo.20078158  \n";
	output << "**Dataset license:** CC BY-NC 4.0; only the released public-domain subset is evaluated.  \n";
	output << "**Split:** deterministic 80/20 hash split by melody ID (FNV-1a modulo 5, fold 0 is test).  \n";
	output << "**Model:** prediction core at benchmark build revision; no MeterHint or HarmonicHint.  \n\n";

	output << "## Corpus and candidate setup\n\n";
	output << "| Quantity | Value |\n|---|---:|\n";
	output << "| Record-declared public-domain melodies | "
		<< inventory.record_declared << " |\n";
	output << "| Pitch sequence files in verified archives | "
		<< inventory.pitch_files_found << " |\n";
	output << "| Duration sequence files in verified archives | "
		<< inventory.duration_files_found << " |\n";
	output << "| Complete filename pairs available | "
		<< inventory.complete_pairs_available << " |\n";
	output << "| Complete pairs parsed by benchmark | "
		<< all_songs << " |\n";
	output << "| Pitch files without duration files | "
		<< inventory.missing_duration_pairs << " |\n";
	output << "| Duration files without pitch files | "
		<< inventory.missing_pitch_pairs << " |\n";
	output << "| Record-to-archive pair shortfall | "
		<< (inventory.record_declared > inventory.complete_pairs_available
			? inventory.record_declared - inventory.complete_pairs_available
			: 0U)
		<< " |\n";
	output << "| Parser-rejected pitch files | "
		<< rejected_files << " |\n";
	output << "| Verified ZIP archives | "
		<< inventory.archives_verified << " |\n";
	output << "| Training melodies | " << train_songs << " |\n";
	output << "| Test melodies | " << test_songs << " |\n";
	output << "| Training events | " << train_events << " |\n";
	output << "| Test events | " << test_events << " |\n";
	output << "| Training-derived duration vocabulary | "
		<< duration_vocabulary.size() << " values |\n";
	output << "| Training pitch range | " << minimum_pitch
		<< " to " << maximum_pitch << " MIDI |\n";
	output << "| Candidate pitch window | +/-12 semitones from last note |\n";
	output << "| Maximum pitch candidates | 12 |\n";
	output << "| Maximum event candidates | 128 |\n";
	output << "| Top-K | 5 |\n";
	output << "| Memory history/order | 96 events / maximum order 4 |\n";
	output << "| Frozen-weight ablation sample | up to 12 test melodies |\n";
	output << "| Infill sample | up to 12 test melodies |\n";
	output << "| Infill beam / candidates per expansion | 8 / 8 |\n\n";

	output << "Duration vocabulary (quarter-note beats): ";
	for (std::size_t index = 0U;
		index < duration_vocabulary.size();
		++index) {
		if (index != 0U) {
			output << ", ";
		}
		output << duration_vocabulary[index].num
			<< "/" << duration_vocabulary[index].den;
	}
	output << "\n\n";

	output << "## Prequential next-event prediction\n\n";
	output << "Each test melody is evaluated in order. The first event bootstraps the engine; every later event is predicted before being observed. Hit@K requires exact agreement on event type, MIDI pitch (for Notes), onset, and duration. Candidate coverage measures whether the actual event existed anywhere in the finite candidate set, separating generator limits from ranking errors.\n\n";
	output << "| Model | Events | Candidate coverage | Exact Hit@1 | Exact Hit@5 | MRR@5 | Pitch Hit@1 | Pitch Hit@5 | Duration Hit@1 |\n";
	output << "|---|---:|---:|---:|---:|---:|---:|---:|---:|\n";
	print_combined_metrics(output, "Full model (online adaptation)", full_metrics);
	output << "\n## Individual layer ranking\n\n";
	output << "Each layer's probability distribution is ranked independently over the full candidate set. NLL is the mean negative log probability assigned to the exact actual event; absent candidates receive a small fixed penalty probability.\n\n";
	output << "| Layer | Events | Candidate coverage | Hit@1 | Hit@5 | MRR | NLL |\n";
	output << "|---|---:|---:|---:|---:|---:|---:|\n";
	print_layer_metrics(output, "Micro", layer_metrics[0]);
	print_layer_metrics(output, "Gravity", layer_metrics[1]);
	print_layer_metrics(output, "Memory", layer_metrics[2]);
	output << "\n## Frozen-weight ablation\n\n";
	output << "Ablations use the same deterministic subset of up to 12 test melodies and the same candidate vocabulary. The paired full-static/full-adaptive-subset rows isolate the effect of online adaptation on exactly the same sequences; no-layer rows disable adaptation and set the removed layer to zero.\n\n";
	output << "| Variant | Events | Candidate coverage | Exact Hit@1 | Exact Hit@5 | MRR@5 | Pitch Hit@1 | Pitch Hit@5 | Duration Hit@1 |\n";
	output << "|---|---:|---:|---:|---:|---:|---:|---:|---:|\n";
	for (const auto& item : ablations) {
		print_combined_metrics(output, item.first, item.second);
	}
	output << "\n## Gap / Infill\n\n";
	output << "One deterministic contiguous gap of 1–3 events is held out from each selected test melody. The exact sum of hidden event durations is supplied as the budget. Sequence Hit@K requires exact event-type, pitch, onset, and duration agreement for the whole gap.\n\n";
	output << "| Quantity | Value |\n|---|---:|\n";
	output << "| Gap attempts | " << infill_metrics.attempted << " |\n";
	output << "| Exact budget completed | ";
	print_rate(output, infill_metrics.exact_budget_satisfied, infill_metrics.attempted);
	output << "\n| Search truncated | ";
	print_rate(output, infill_metrics.search_truncated, infill_metrics.attempted);
	output << "\n| Exact sequence Hit@1 | ";
	print_rate(output, infill_metrics.exact_sequence_hit_at_1, infill_metrics.attempted);
	output << "\n| Exact sequence Hit@5 | ";
	print_rate(output, infill_metrics.exact_sequence_hit_at_5, infill_metrics.attempted);
	output << "\n| Hidden events | " << infill_metrics.total_hidden_events << " |\n";
	output << "\nSearch truncation means at least one configured per-step candidate or beam-width limit pruned branches; it is expected in this bounded search.\n";
	output << "\n## Interpretation and limitations\n\n";
	output << "- This is a symbolic monophonic melody benchmark, not an audio transcription benchmark and not a polyphonic piano benchmark.\n";
	output << "- The benchmark intentionally uses a bounded operating point: up to 12 pitch candidates, 128 event candidates, 8 training-derived durations, a 96-event/4-order memory window, and an 8-wide Infill beam. These caps keep the run practical and are not the predictor's maximum-capacity configuration.\n";
	output << "- JSMel provides separate pitch and duration text sequences for its monophonic main melodies. The public release contains 547 public-domain compositions; dataset metadata and symbolic encodings are distributed under CC BY-NC 4.0.\n";
	output << "- The Zenodo record describes 547 public-domain melodies. The report evaluates only complete, parseable pitch/duration pairs actually present in the pinned archives; it does not invent the difference if the deposited files are incomplete.\n";
	output << "- The benchmark derives its duration vocabulary and pitch range from the training split only. Test melodies do not influence these candidate-generation parameters.\n";
	output << "- Exact Hit@K is deliberately strict. Pitch Hit@K and Duration Hit@1 help diagnose whether misses come from pitch prediction or rhythm vocabulary.\n";
	output << "- This single deterministic split is an initial empirical benchmark, not a statistically exhaustive evaluation. No parameter tuning was performed on the test fold.\n";
	output << "- The released benchmark report contains aggregate metrics only; the downloaded melody data are not committed to this repository.\n";
	output << "\n### Dataset citation\n\n";
	output << "Matsunaga, Rie; Ishimoto, Taichi; Hartono, Pitoyo; Abe, Jun-ichi. JSMel: Public-domain melody subset (547 songs), version 2. Zenodo. https://doi.org/10.5281/zenodo.20078158\n";
	output << "\nDataset paper: Matsunaga et al. (2026), JSMel: A dataset of 960 song melodies widely shared in contemporary Japan, Data in Brief, article 112869.\n";
}

void write_json_summary(
	const std::filesystem::path& output_path,
	std::size_t all_songs,
	std::size_t train_songs,
	std::size_t test_songs,
	std::uint64_t rejected_files,
	const DatasetInventory& inventory,
	std::size_t train_events,
	std::size_t test_events,
	const CombinedMetrics& full_metrics,
	const std::array<LayerMetrics, 3>& layer_metrics,
	const std::vector<std::pair<std::string, CombinedMetrics>>& ablations,
	const InfillMetrics& infill_metrics
) {
	std::ofstream output(output_path);
	if (!output) {
		throw std::runtime_error("Could not write JSON summary");
	}
	output << std::fixed << std::setprecision(8);
	output << "{\n";
	output << "  \"dataset\": \"JSMel public-domain subset v2\",\n";
	output << "  \"doi\": \"10.5281/zenodo.20078158\",\n";
	output << "  \"dataset_inventory\": {"
		<< "\"record_declared\": " << inventory.record_declared
		<< ", \"pitch_files_found\": " << inventory.pitch_files_found
		<< ", \"duration_files_found\": " << inventory.duration_files_found
		<< ", \"complete_pairs_available\": "
		<< inventory.complete_pairs_available
		<< ", \"missing_pitch_pairs\": "
		<< inventory.missing_pitch_pairs
		<< ", \"missing_duration_pairs\": "
		<< inventory.missing_duration_pairs
		<< ", \"archives_verified\": "
		<< inventory.archives_verified << "},\n";
	output << "  \"songs\": {\"complete_pairs_parsed\": "
		<< all_songs
		<< ", \"train\": " << train_songs
		<< ", \"test\": " << test_songs
		<< ", \"parser_rejected_files\": "
		<< rejected_files << "},\n";
	output << "  \"events\": {\"train\": " << train_events
		<< ", \"test\": " << test_events << "},\n";
	output << "  \"full_adaptive\": {\"samples\": " << full_metrics.samples
		<< ", \"candidate_coverage\": ";
	output << (full_metrics.samples == 0U ? 0.0 :
		static_cast<double>(full_metrics.candidate_covered) /
			static_cast<double>(full_metrics.samples));
	output << ", \"exact_hit_at_1\": ";
	output << (full_metrics.samples == 0U ? 0.0 :
		static_cast<double>(full_metrics.hit_at_1) /
			static_cast<double>(full_metrics.samples));
	output << ", \"exact_hit_at_5\": ";
	output << (full_metrics.samples == 0U ? 0.0 :
		static_cast<double>(full_metrics.hit_at_5) /
			static_cast<double>(full_metrics.samples));
	output << ", \"mrr_at_5\": ";
	output << (full_metrics.samples == 0U ? 0.0 :
		full_metrics.reciprocal_rank_at_5_sum /
			static_cast<double>(full_metrics.samples));
	output << "},\n";
	output << "  \"layers\": {\n";
	const std::array<std::string, 3> names{{
		"micro", "gravity", "memory"
	}};
	for (std::size_t index = 0U; index < layer_metrics.size(); ++index) {
		const LayerMetrics& metric = layer_metrics[index];
		output << "    \"" << names[index] << "\": {\"samples\": "
			<< metric.samples << ", \"coverage\": "
			<< (metric.samples == 0U ? 0.0 :
				static_cast<double>(metric.covered) /
					static_cast<double>(metric.samples))
			<< ", \"hit_at_1\": "
			<< (metric.samples == 0U ? 0.0 :
				static_cast<double>(metric.hit_at_1) /
					static_cast<double>(metric.samples))
			<< ", \"hit_at_5\": "
			<< (metric.samples == 0U ? 0.0 :
				static_cast<double>(metric.hit_at_5) /
					static_cast<double>(metric.samples))
			<< ", \"mrr\": "
			<< (metric.samples == 0U ? 0.0 :
				metric.reciprocal_rank_sum /
					static_cast<double>(metric.samples))
			<< "}";
		if (index + 1U != layer_metrics.size()) {
			output << ",";
		}
		output << "\n";
	}
	output << "  },\n";
	output << "  \"ablations\": [\n";
	for (std::size_t index = 0U; index < ablations.size(); ++index) {
		const CombinedMetrics& metric = ablations[index].second;
		output << "    {\"variant\": \"" << ablations[index].first
			<< "\", \"samples\": " << metric.samples
			<< ", \"candidate_coverage\": "
			<< (metric.samples == 0U ? 0.0 :
				static_cast<double>(metric.candidate_covered) /
					static_cast<double>(metric.samples))
			<< ", \"exact_hit_at_1\": "
			<< (metric.samples == 0U ? 0.0 :
				static_cast<double>(metric.hit_at_1) /
					static_cast<double>(metric.samples))
			<< ", \"exact_hit_at_5\": "
			<< (metric.samples == 0U ? 0.0 :
				static_cast<double>(metric.hit_at_5) /
					static_cast<double>(metric.samples))
			<< "}";
		if (index + 1U != ablations.size()) {
			output << ",";
		}
		output << "\n";
	}
	output << "  ],\n";
	output << "  \"infill\": {\"attempted\": " << infill_metrics.attempted
		<< ", \"budget_completed\": "
		<< (infill_metrics.attempted == 0U ? 0.0 :
			static_cast<double>(infill_metrics.exact_budget_satisfied) /
				static_cast<double>(infill_metrics.attempted))
		<< ", \"sequence_hit_at_1\": "
		<< (infill_metrics.attempted == 0U ? 0.0 :
			static_cast<double>(infill_metrics.exact_sequence_hit_at_1) /
				static_cast<double>(infill_metrics.attempted))
		<< ", \"sequence_hit_at_5\": "
		<< (infill_metrics.attempted == 0U ? 0.0 :
			static_cast<double>(infill_metrics.exact_sequence_hit_at_5) /
				static_cast<double>(infill_metrics.attempted))
		<< ", \"search_truncated\": "
		<< (infill_metrics.attempted == 0U ? 0.0 :
			static_cast<double>(infill_metrics.search_truncated) /
				static_cast<double>(infill_metrics.attempted))
		<< "}\n";
	output << "}\n";
}

} // namespace

std::uint64_t read_json_unsigned(
	const std::filesystem::path& path,
	const std::string& field,
	std::uint64_t fallback
) {
	std::ifstream input(path);
	if (!input) {
		return fallback;
	}
	std::ostringstream buffer;
	buffer << input.rdbuf();
	const std::string content = buffer.str();
	const std::string key = "\"" + field + "\"";
	const std::size_t key_position = content.find(key);
	if (key_position == std::string::npos) {
		return fallback;
	}
	const std::size_t colon = content.find(':', key_position + key.size());
	if (colon == std::string::npos) {
		return fallback;
	}
	std::size_t position = colon + 1U;
	while (position < content.size() &&
		std::isspace(static_cast<unsigned char>(content[position]))) {
		++position;
	}
	if (position >= content.size() ||
		!std::isdigit(static_cast<unsigned char>(content[position]))) {
		return fallback;
	}
	std::uint64_t value = 0U;
	while (position < content.size() &&
		std::isdigit(static_cast<unsigned char>(content[position]))) {
		const std::uint64_t digit =
			static_cast<std::uint64_t>(content[position] - '0');
		if (value >
			(std::numeric_limits<std::uint64_t>::max() - digit) / 10U) {
			return fallback;
		}
		value = value * 10U + digit;
		++position;
	}
	return value;
}

DatasetInventory load_dataset_inventory(
	const std::filesystem::path& dataset_root,
	std::size_t parsed_melodies
) {
	const std::filesystem::path path =
		dataset_root / "jsmel-ingest-summary.json";
	DatasetInventory inventory;
	inventory.pitch_files_found = read_json_unsigned(
		path,
		"pitch_files_found",
		static_cast<std::uint64_t>(parsed_melodies)
	);
	inventory.duration_files_found = read_json_unsigned(
		path,
		"duration_files_found",
		static_cast<std::uint64_t>(parsed_melodies)
	);
	inventory.complete_pairs_available = read_json_unsigned(
		path,
		"complete_pitch_duration_pairs",
		static_cast<std::uint64_t>(parsed_melodies)
	);
	inventory.missing_pitch_pairs = read_json_unsigned(
		path,
		"missing_pitch_pairs",
		0U
	);
	inventory.missing_duration_pairs = read_json_unsigned(
		path,
		"missing_duration_pairs",
		0U
	);
	inventory.archives_verified = read_json_unsigned(
		path,
		"archives_verified",
		0U
	);
	inventory.record_declared = read_json_unsigned(
		path,
		"record_describes_melodies",
		547U
	);
	return inventory;
}

int main(int argc, char** argv) {
	try {
		if (argc != 4) {
			std::cerr << "Usage: jsmel_benchmark <dataset-root> <report.md> <report.json>\n";
			return 2;
		}
		const std::filesystem::path dataset_root(argv[1]);
		const std::filesystem::path markdown_path(argv[2]);
		const std::filesystem::path json_path(argv[3]);

		std::uint64_t rejected_files = 0U;
		const std::vector<Melody> melodies =
			load_melodies(dataset_root, rejected_files);
		const DatasetInventory inventory = load_dataset_inventory(
			dataset_root,
			melodies.size()
		);
		if (melodies.size() < 10U) {
			throw std::runtime_error(
				"Too few valid melodies found; check dataset extraction and file format"
			);
		}

		std::vector<Melody> training;
		std::vector<Melody> testing;
		std::map<std::pair<std::int64_t, std::int64_t>, std::uint64_t>
			duration_counts;
		std::size_t training_events = 0U;
		std::size_t testing_events = 0U;
		std::int16_t minimum_pitch = 127;
		std::int16_t maximum_pitch = 0;

		for (const Melody& melody : melodies) {
			if (fnv1a(melody.id) % split_modulus == test_fold) {
				testing.push_back(melody);
				testing_events += melody.events.size();
			} else {
				training.push_back(melody);
				training_events += melody.events.size();
				for (const MusicalEvent& event : melody.events) {
					++duration_counts[{
						event.duration.num,
						event.duration.den
					}];
					if (event.midi_pitch.has_value()) {
						minimum_pitch = std::min(
							minimum_pitch,
							*event.midi_pitch
						);
						maximum_pitch = std::max(
							maximum_pitch,
							*event.midi_pitch
						);
					}
				}
			}
		}
		if (training.empty() || testing.empty() ||
			minimum_pitch > maximum_pitch) {
			throw std::runtime_error("Deterministic train/test split is empty");
		}

		std::vector<std::pair<Rational, std::uint64_t>> ranked_durations;
		for (const auto& item : duration_counts) {
			ranked_durations.push_back({
				Rational{item.first.first, item.first.second},
				item.second
			});
		}
		std::stable_sort(
			ranked_durations.begin(),
			ranked_durations.end(),
			[](const auto& left, const auto& right) {
				if (left.second != right.second) {
					return left.second > right.second;
				}
				return prediction::rational_less(
					left.first,
					right.first
				);
			}
		);
		if (ranked_durations.size() > duration_vocabulary_limit) {
			ranked_durations.resize(duration_vocabulary_limit);
		}
		std::vector<Rational> duration_vocabulary;
		duration_vocabulary.reserve(ranked_durations.size());
		for (const auto& item : ranked_durations) {
			duration_vocabulary.push_back(item.first);
		}

		std::cout << "Loaded " << melodies.size()
			<< " complete melodies; train=" << training.size()
			<< ", test=" << testing.size()
			<< ", training events=" << training_events
			<< ", test events=" << testing_events
			<< "\nStarting full adaptive prequential evaluation.\n"
			<< std::flush;
		const EngineParameters full_parameters = make_parameters(
			duration_vocabulary,
			minimum_pitch,
			maximum_pitch,
			"full-adaptive"
		);
		CombinedMetrics full_metrics;
		std::array<LayerMetrics, 3> layer_metrics{};
		evaluate_online(
			testing,
			full_parameters,
			full_metrics,
			&layer_metrics
		);

		std::stable_sort(
			testing.begin(),
			testing.end(),
			[](const Melody& left, const Melody& right) {
				return fnv1a(left.id) < fnv1a(right.id);
			}
		);
		std::cout << "Full adaptive evaluation complete; starting frozen-weight ablations.\n"
			<< std::flush;
		std::vector<Melody> ablation_sample = testing;
		if (ablation_sample.size() > ablation_song_limit) {
			ablation_sample.resize(ablation_song_limit);
		}
		std::vector<std::pair<std::string, CombinedMetrics>> ablations;
		const std::array<std::string, 5> variants{{
			"full-static",
			"full-adaptive-subset",
			"no-micro",
			"no-gravity",
			"no-memory"
		}};
		for (const std::string& variant : variants) {
			CombinedMetrics metrics;
			const EngineParameters parameters = make_parameters(
				duration_vocabulary,
				minimum_pitch,
				maximum_pitch,
				variant
			);
			evaluate_online(
				ablation_sample,
				parameters,
				metrics,
				nullptr
			);
			ablations.push_back({variant, metrics});
		}

		std::cout << "Ablations complete; starting exact-budget Infill evaluation.\n"
			<< std::flush;
		const EngineParameters infill_parameters = make_parameters(
			duration_vocabulary,
			minimum_pitch,
			maximum_pitch,
			"full-static"
		);
		const InfillMetrics infill_metrics = evaluate_infill(
			testing,
			infill_parameters,
			infill_song_limit
		);

		write_markdown_report(
			markdown_path,
			melodies.size(),
			training.size(),
			testing.size(),
			rejected_files,
			inventory,
			training_events,
			testing_events,
			duration_vocabulary,
			minimum_pitch,
			maximum_pitch,
			full_metrics,
			layer_metrics,
			ablations,
			infill_metrics
		);
		write_json_summary(
			json_path,
			melodies.size(),
			training.size(),
			testing.size(),
			rejected_files,
			inventory,
			training_events,
			testing_events,
			full_metrics,
			layer_metrics,
			ablations,
			infill_metrics
		);

		std::ifstream report(markdown_path);
		std::cout << report.rdbuf();
		std::cout << "\nJSON summary: " << json_path.string() << "\n";
		return 0;
	} catch (const std::exception& error) {
		std::cerr << "Benchmark failed: " << error.what() << "\n";
		return 1;
	}
}
