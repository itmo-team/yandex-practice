#include "modules/normalizer/classifier.h"

#include "modules/normalizer/embedding_model.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cctype>
#include <fstream>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace prices {
    namespace {

        std::string NormalizeText(std::string text) {
            for (std::size_t i = 0; i < text.size(); ++i) {
                const auto byte = static_cast<unsigned char>(text[i]);
                if (byte >= 'A' && byte <= 'Z') {
                    text[i] = static_cast<char>(byte - 'A' + 'a');
                } else if (byte == 0xD0 && i + 1 < text.size()) {
                    const auto next = static_cast<unsigned char>(text[i + 1]);
                    if (next == 0x81) {
                        text[i] = static_cast<char>(0xD1);
                        text[i + 1] = static_cast<char>(0x91);
                    } else if (next >= 0x90 && next <= 0x9F) {
                        text[i + 1] = static_cast<char>(next + 0x20);
                    } else if (next >= 0xA0 && next <= 0xAF) {
                        text[i] = static_cast<char>(0xD1);
                        text[i + 1] = static_cast<char>(next - 0x20);
                    }
                }
            }
            const auto replace_all = [&text](std::string_view from, std::string_view to) {
                std::size_t position = 0;
                while ((position = text.find(from, position)) != std::string::npos) {
                    text.replace(position, from.size(), to);
                    position += to.size();
                }
            };
            replace_all("ё", "е");
            replace_all("–", " ");
            replace_all("—", " ");
            replace_all("-", " ");

            std::string normalized;
            bool pending_space = false;
            for (const unsigned char byte : text) {
                if (byte < 0x80 && !std::isalnum(byte)) {
                    pending_space = !normalized.empty();
                    continue;
                }
                if (pending_space) normalized.push_back(' ');
                normalized.push_back(static_cast<char>(byte));
                pending_space = false;
            }
            return normalized;
        }

        std::string Trim(std::string value) {
            const auto first = value.find_first_not_of(" \t\r\n");
            if (first == std::string::npos) return {};
            const auto last = value.find_last_not_of(" \t\r\n");
            return value.substr(first, last - first + 1);
        }

        std::vector<Classifier::TrainingExample> ReadTrainingExamples(const std::filesystem::path& path) {
            std::ifstream input(path);
            if (!input) throw std::runtime_error("Cannot open operation examples file: " + path.string());

            std::vector<Classifier::TrainingExample> examples;
            const auto data = nlohmann::json::parse(input);
            if (!data.is_array()) {
                throw std::runtime_error("Operation examples JSON must contain an array of categories");
            }
            for (const auto& category : data) {
                if (!category.is_object() || !category.contains("name") ||
                    !category.at("name").is_string() || !category.contains("examples") ||
                    !category.at("examples").is_array()) {
                    throw std::runtime_error("Each operation category must have a name and examples array");
                }
                const auto name = category.at("name").get<std::string>();
                for (const auto& example : category.at("examples")) {
                    if (!example.is_string()) {
                        throw std::runtime_error("Operation examples must be strings");
                    }
                    examples.push_back({name, example.get<std::string>()});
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
            std::size_t category_index{};
            std::vector<float> embedding;
        };

        std::unique_ptr<EmbeddingModel> model;
        Embedder embedder;
        std::vector<std::string> categories;
        std::vector<std::vector<double>> weights;
        std::unordered_map<std::string, std::string> classification_cache;
        double min_score;
        double min_margin;
        double ridge_alpha;
        std::mutex mutex;

        Impl(
            std::vector<TrainingExample> examples,
            Embedder embedding_function,
            double minimum_score,
            double margin_threshold,
            double alpha)
            : embedder(std::move(embedding_function)),
              min_score(minimum_score),
              min_margin(margin_threshold),
              ridge_alpha(alpha) {
            Initialize(std::move(examples));
        }

        Impl(
            const std::filesystem::path& examples_path,
            const std::filesystem::path& model_path,
            double minimum_score,
            double margin_threshold,
            double alpha)
            : model(std::make_unique<EmbeddingModel>(model_path)),
              embedder([this](std::string_view text) { return model->GetEmbedding(text); }),
              min_score(minimum_score),
              min_margin(margin_threshold),
              ridge_alpha(alpha) {
            Initialize(ReadTrainingExamples(examples_path));
        }

        void Initialize(std::vector<TrainingExample> examples) {
            ValidateThresholds(min_score, min_margin, ridge_alpha);
            if (!embedder) throw std::invalid_argument("Classifier embedder must be set");

            std::unordered_map<std::string, std::size_t> category_indices;
            std::unordered_map<std::string, std::size_t> example_labels;
            std::vector<TrainingRow> rows;
            bool has_unknown = false;
            std::size_t embedding_size = 0;

            for (auto& example : examples) {
                example.category = Trim(std::move(example.category));
                example.text = Trim(std::move(example.text));
                const auto category_key = NormalizeText(example.category);
                const auto example_key = NormalizeText(example.text);
                if (category_key.empty() || example_key.empty()) continue;

                auto [category_it, inserted] = category_indices.emplace(category_key, categories.size());
                if (inserted) categories.push_back(example.category);
                const auto category_index = category_it->second;
                has_unknown = has_unknown || category_key == "unknown";

                if (const auto duplicate = example_labels.find(example_key); duplicate != example_labels.end()) {
                    if (duplicate->second != category_index) {
                        throw std::invalid_argument("A training phrase belongs to multiple categories");
                    }
                    continue;
                }
                example_labels.emplace(example_key, category_index);

                auto embedding = NormalizeEmbedding(embedder(example.text));
                if (embedding_size == 0) {
                    embedding_size = embedding.size();
                } else if (embedding.size() != embedding_size) {
                    throw std::runtime_error("Training embeddings have different sizes");
                }
                rows.push_back({category_index, std::move(embedding)});
            }

            if (!has_unknown) throw std::invalid_argument("Ridge training data must include the unknown category");
            if (categories.size() < 2 || rows.size() < categories.size()) {
                throw std::invalid_argument("Ridge training data must contain examples for multiple categories");
            }
            for (std::size_t category_index = 0; category_index < categories.size(); ++category_index) {
                if (std::none_of(rows.begin(), rows.end(), [category_index](const TrainingRow& row) {
                        return row.category_index == category_index;
                    })) {
                    throw std::invalid_argument("Every Ridge category must have a training example");
                }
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
                    double value = rows[i].category_index == category_index ? 1.0 : 0.0;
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

        std::string Classify(std::string_view operation) {
            const auto normalized = NormalizeText(std::string(operation));
            if (normalized.empty()) return "unknown";

            std::lock_guard lock(mutex);
            if (const auto cached = classification_cache.find(normalized); cached != classification_cache.end()) {
                return cached->second;
            }

            const auto query = NormalizeEmbedding(embedder(operation));
            if (query.size() != weights.front().size()) {
                throw std::runtime_error("Query and training embeddings have different sizes");
            }

            std::size_t best_index = 0;
            double best_score = -std::numeric_limits<double>::infinity();
            double second_score = -std::numeric_limits<double>::infinity();
            for (std::size_t category_index = 0; category_index < weights.size(); ++category_index) {
                double score = 0.0;
                for (std::size_t dimension = 0; dimension < query.size(); ++dimension) {
                    score += weights[category_index][dimension] * query[dimension];
                }
                if (score > best_score) {
                    second_score = best_score;
                    best_score = score;
                    best_index = category_index;
                } else if (score > second_score) {
                    second_score = score;
                }
            }

            const auto category_key = NormalizeText(categories[best_index]);
            std::string result = "unknown";
            if (category_key == "unknown" ||
                (best_score >= min_score && best_score - second_score >= min_margin)) {
                result = categories[best_index];
            }
            classification_cache.emplace(normalized, result);
            return result;
        }
    };

    Classifier::Classifier(
        const std::filesystem::path& examples_path,
        const std::filesystem::path& model_path,
        double min_score,
        double min_margin,
        double ridge_alpha)
        : impl_(std::make_unique<Impl>(examples_path, model_path, min_score, min_margin, ridge_alpha)) {}

    Classifier::Classifier(
        std::vector<TrainingExample> training_examples,
        Embedder embedder,
        double min_score,
        double min_margin,
        double ridge_alpha)
        : impl_(std::make_unique<Impl>(
              std::move(training_examples), std::move(embedder), min_score, min_margin, ridge_alpha)) {}

    Classifier::~Classifier() = default;
    Classifier::Classifier(Classifier&&) noexcept = default;
    Classifier& Classifier::operator=(Classifier&&) noexcept = default;

    std::string Classifier::Classify(std::string_view operation) {
        if (!impl_) throw std::logic_error("Classifier has been moved from");
        return impl_->Classify(operation);
    }

}  // namespace prices
