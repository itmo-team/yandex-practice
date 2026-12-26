#include "modules/normalizer/classifier.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <mutex>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <unordered_map>
#include <utility>

#include "modules/normalizer/embedding_model.h"
#include "modules/normalizer/text.h"

namespace prices {
    namespace {

        std::string Trim(std::string value) {
            const auto first = value.find_first_not_of(" \t\r\n");
            if (first == std::string::npos) return {};
            const auto last = value.find_last_not_of(" \t\r\n");
            return value.substr(first, last - first + 1);
        }

        std::vector<Classifier::TrainingExample> ReadTrainingExamples(
            const std::filesystem::path& path,
            std::optional<double>& min_score) {
            std::ifstream input(path);
            if (!input) throw std::runtime_error("Cannot open operation examples file: " + path.string());

            std::vector<Classifier::TrainingExample> examples;
            const auto data = nlohmann::json::parse(input);
            const auto& operations = data.is_object() ? data.at("operations") : data;
            if (!operations.is_array()) {
                throw std::runtime_error("Operation examples JSON must contain an array of categories");
            }
            if (!min_score && data.contains("min_score")) min_score = data.at("min_score").get<double>();
            for (const auto& category : operations) {
                if (category.is_string()) {
                    auto name = category.get<std::string>();
                    examples.push_back({name, name});
                    continue;
                }
                const auto name = category.at("name").get<std::string>();
                if (category.contains("examples") && !category.at("examples").is_array()) {
                    throw std::invalid_argument("Operation examples must be an array");
                }
                if (!category.contains("examples") || category.at("examples").empty()) {
                    examples.push_back({name, name});
                    continue;
                }
                for (const auto& example : category.at("examples")) {
                    if (!example.is_string()) {
                        throw std::runtime_error("Operation examples must be strings");
                    }
                    examples.push_back({name, example.get<std::string>()});
                }
            }
            if (data.contains("negative_examples")) {
                for (const auto& text : data.at("negative_examples").get<std::vector<std::string>>()) {
                    examples.push_back({{}, text, true});
                }
            }
            return examples;
        }

        std::vector<float> NormalizeEmbedding(std::vector<float> embedding) {
            double squared_norm = 0.0;
            for (const auto value : embedding) {
                if (!std::isfinite(value)) throw std::runtime_error("Embedding contains a non-finite value");
                squared_norm += static_cast<double>(value) * value;
            }
            if (embedding.empty() || squared_norm <= 0.0) {
                throw std::runtime_error("Embedding must have a nonzero size and norm");
            }
            const auto norm = std::sqrt(squared_norm);
            for (auto& value : embedding) value = static_cast<float>(value / norm);
            return embedding;
        }

        void ValidateThresholds(double min_score, double min_margin, double ridge_alpha) {
            if (!std::isfinite(min_score) || !std::isfinite(min_margin) || min_margin < 0.0 ||
                !std::isfinite(ridge_alpha) || ridge_alpha <= 0.0) {
                throw std::invalid_argument("Invalid Ridge classifier thresholds or regularization");
            }
        }

    }  // namespace

    struct Classifier::Impl {
            struct TrainingRow {
                    std::optional<std::size_t> category_index;
                    std::vector<float> embedding;
            };

            Embedder embedder;
            std::vector<std::string> categories;
            std::vector<std::vector<double>> weights;
            std::unordered_map<std::string, std::optional<std::size_t>> known_labels;
            std::unordered_map<std::string, Ranking> ranking_cache;
            ScoreKind score_kind = ScoreKind::kRidge;
            double min_score;
            double min_margin;
            double ridge_alpha;
            std::mutex mutex;

            Impl(
                std::vector<TrainingExample> examples,
                Embedder embedding_function,
                std::optional<double> minimum_score,
                double margin_threshold,
                double alpha)
                : embedder(std::move(embedding_function)),
                  min_score(minimum_score.value_or(0.20)),
                  min_margin(margin_threshold),
                  ridge_alpha(alpha) {
                Initialize(std::move(examples), minimum_score);
            }

            void Initialize(std::vector<TrainingExample> examples, std::optional<double> minimum_score) {
                ValidateThresholds(min_score, min_margin, ridge_alpha);
                if (!embedder) throw std::invalid_argument("Classifier embedder must be set");

                std::unordered_map<std::string, std::size_t> category_indices;
                std::vector<TrainingRow> rows;
                std::size_t embedding_size = 0;

                for (auto& example : examples) {
                    example.category = Trim(std::move(example.category));
                    example.text = Trim(std::move(example.text));
                    const auto category_key = NormalizeText(example.category);
                    const auto example_key = NormalizeText(example.text);
                    if (example_key.empty()) continue;
                    std::optional<std::size_t> category_index;
                    if (!example.negative) {
                        if (category_key.empty() || category_key == "unknown") continue;
                        auto [category_it, inserted] = category_indices.emplace(category_key, categories.size());
                        if (inserted) categories.push_back(example.category);
                        category_index = category_it->second;
                    }

                    const auto [label, inserted] = known_labels.emplace(example_key, category_index);
                    if (label->second != category_index) {
                        throw std::invalid_argument("A training phrase belongs to multiple categories");
                    }
                    if (!inserted) continue;

                    auto embedding = NormalizeEmbedding(embedder(example.text));
                    if (embedding_size == 0) {
                        embedding_size = embedding.size();
                    } else if (embedding.size() != embedding_size) {
                        throw std::runtime_error("Training embeddings have different sizes");
                    }
                    rows.push_back({category_index, std::move(embedding)});
                }

                if (categories.empty()) {
                    throw std::invalid_argument("Specify at least one operation");
                }
                for (const auto& [key, index] : category_indices) {
                    const auto label = known_labels.emplace(key, index).first;
                    if (label->second != index) throw std::invalid_argument("Conflicting operation label: " + key);
                }
                // One reference per label needs no training. The dot product of unit vectors is cosine similarity.
                if (rows.size() == categories.size()) {
                    score_kind = ScoreKind::kCosineSimilarity;
                    min_score = minimum_score.value_or(0.87);
                    for (const auto& row : rows) {
                        weights.emplace_back(row.embedding.begin(), row.embedding.end());
                    }
                    return;
                }

                Train(rows, embedding_size);
            }

            void Train(const std::vector<TrainingRow>& rows, std::size_t embedding_size) {
                const auto sample_count = rows.size();
                const auto category_count = categories.size();
                std::vector<std::vector<double>> gram(sample_count, std::vector<double>(sample_count, 0.0));
                for (std::size_t i = 0; i < sample_count; ++i) {
                    for (std::size_t j = 0; j <= i; ++j) {
                        double dot = 0.0;
                        for (std::size_t dimension = 0; dimension < embedding_size; ++dimension) {
                            dot += static_cast<double>(rows[i].embedding[dimension]) * rows[j].embedding[dimension];
                        }
                        gram[i][j] = dot;
                        gram[j][i] = dot;
                    }
                    gram[i][i] += ridge_alpha;
                }

                // Dual Ridge solution: (X X^T + alpha I) A = Y, then W = X^T A.
                std::vector<std::vector<double>> lower(sample_count, std::vector<double>(sample_count, 0.0));
                for (std::size_t i = 0; i < sample_count; ++i) {
                    for (std::size_t j = 0; j <= i; ++j) {
                        double value = gram[i][j];
                        for (std::size_t k = 0; k < j; ++k) value -= lower[i][k] * lower[j][k];
                        if (i == j) {
                            if (value <= 0.0 || !std::isfinite(value)) {
                                throw std::runtime_error("Ridge Gram matrix is not positive definite");
                            }
                            lower[i][j] = std::sqrt(value);
                        } else {
                            lower[i][j] = value / lower[j][j];
                        }
                    }
                }

                std::vector<std::vector<double>> dual(sample_count, std::vector<double>(category_count, 0.0));
                for (std::size_t category_index = 0; category_index < category_count; ++category_index) {
                    std::vector<double> forward(sample_count, 0.0);
                    for (std::size_t i = 0; i < sample_count; ++i) {
                        // Unrelated services lower every score without competing in the ranking.
                        const auto label = rows[i].category_index;
                        double value = label == category_index ? 1.0 : 0.0;
                        if (!label) value = -0.5;
                        for (std::size_t j = 0; j < i; ++j) value -= lower[i][j] * forward[j];
                        forward[i] = value / lower[i][i];
                    }
                    for (std::size_t reverse = sample_count; reverse-- > 0;) {
                        double value = forward[reverse];
                        for (std::size_t j = reverse + 1; j < sample_count; ++j) {
                            value -= lower[j][reverse] * dual[j][category_index];
                        }
                        dual[reverse][category_index] = value / lower[reverse][reverse];
                    }
                }

                weights.assign(category_count, std::vector<double>(embedding_size, 0.0));
                for (std::size_t sample = 0; sample < sample_count; ++sample) {
                    for (std::size_t category_index = 0; category_index < category_count; ++category_index) {
                        const auto coefficient = dual[sample][category_index];
                        for (std::size_t dimension = 0; dimension < embedding_size; ++dimension) {
                            weights[category_index][dimension] += coefficient * rows[sample].embedding[dimension];
                        }
                    }
                }
            }

            Ranking Rank(std::string_view operation) {
                Ranking result{{}, std::nullopt, score_kind};
                const auto normalized = NormalizeText(operation);
                if (normalized.empty()) return result;

                const std::string text(operation);
                std::lock_guard lock(mutex);
                if (const auto cached = ranking_cache.find(text); cached != ranking_cache.end()) {
                    return cached->second;
                }

                const auto query = NormalizeEmbedding(embedder(text));
                if (query.size() != weights.front().size()) {
                    throw std::runtime_error("Query and training embeddings have different sizes");
                }

                result.candidates.reserve(categories.size());
                for (std::size_t i = 0; i < categories.size(); ++i) {
                    double score = 0.0;
                    for (std::size_t dimension = 0; dimension < query.size(); ++dimension) {
                        score += weights[i][dimension] * query[dimension];
                    }
                    if (score_kind == ScoreKind::kCosineSimilarity) {
                        score = std::clamp(score, -1.0, 1.0);
                    }
                    result.candidates.push_back({categories[i], score});
                }
                std::stable_sort(result.candidates.begin(), result.candidates.end(), [](const Candidate& left, const Candidate& right) {
                    return left.score > right.score;
                });

                const auto& best = result.candidates.front();
                const bool clear_winner = result.candidates.size() == 1 ||
                                          (best.score > result.candidates[1].score && best.score - result.candidates[1].score >= min_margin);
                // Explicit labels, including negatives, take precedence over a prediction.
                if (const auto exact = known_labels.find(normalized); exact != known_labels.end()) {
                    if (exact->second) result.accepted_category = categories[*exact->second];
                } else if (best.score >= min_score && clear_winner) {
                    result.accepted_category = best.category;
                }
                ranking_cache.emplace(text, result);
                return result;
            }

            std::string Classify(std::string_view operation) {
                const auto exact = known_labels.find(NormalizeText(operation));
                if (exact != known_labels.end()) return exact->second ? categories[*exact->second] : "unknown";
                return Rank(operation).accepted_category.value_or("unknown");
            }
    };

    Classifier::Classifier(
        const std::filesystem::path& examples_path,
        const std::filesystem::path& model_path,
        std::optional<double> min_score,
        double min_margin,
        double ridge_alpha) {
        auto examples = ReadTrainingExamples(examples_path, min_score);
        auto model = std::make_shared<EmbeddingModel>(model_path);
        impl_ = std::make_unique<Impl>(
            std::move(examples),
            [model](std::string_view text) { return model->GetEmbedding(text); },
            min_score,
            min_margin,
            ridge_alpha);
    }

    Classifier::Classifier(
        std::vector<TrainingExample> training_examples,
        Embedder embedder,
        std::optional<double> min_score,
        double min_margin,
        double ridge_alpha)
        : impl_(std::make_unique<Impl>(
              std::move(training_examples),
              std::move(embedder),
              min_score,
              min_margin,
              ridge_alpha)) {}

    Classifier::~Classifier() = default;
    Classifier::Classifier(Classifier&&) noexcept = default;
    Classifier& Classifier::operator=(Classifier&&) noexcept = default;

    Classifier Classifier::WithLabels(std::vector<TrainingExample> labels, double min_similarity, double min_margin) const {
        if (!impl_) throw std::logic_error("Classifier has been moved from");
        return Classifier(std::move(labels), impl_->embedder, min_similarity, min_margin);
    }

    Classifier::Ranking Classifier::Rank(std::string_view operation) const {
        if (!impl_) throw std::logic_error("Classifier has been moved from");
        return impl_->Rank(operation);
    }

    std::string Classifier::Classify(std::string_view operation) const {
        if (!impl_) throw std::logic_error("Classifier has been moved from");
        return impl_->Classify(operation);
    }

}  // namespace prices
