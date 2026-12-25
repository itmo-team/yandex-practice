#include "modules/normalizer/classifier.h"

#include "modules/normalizer/embedding_model.h"

#include <algorithm>
#include <cmath>
#include <cctype>
#include <fstream>
#include <mutex>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace prices {
    namespace {

        std::string NormalizeOperation(std::string text) {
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

        std::vector<std::string> ReadOperations(const std::filesystem::path& path) {
            std::ifstream input(path);
            if (!input) throw std::runtime_error("Cannot open operations file: " + path.string());

            std::vector<std::string> result;
            std::string line;
            while (std::getline(input, line)) result.push_back(std::move(line));
            return result;
        }

        double CosineSimilarity(const std::vector<float>& left, const std::vector<float>& right) {
            if (left.empty() || left.size() != right.size()) {
                throw std::invalid_argument("Embedding vectors must have the same nonzero size");
            }
            double dot = 0.0;
            double left_norm = 0.0;
            double right_norm = 0.0;
            for (std::size_t i = 0; i < left.size(); ++i) {
                dot += static_cast<double>(left[i]) * right[i];
                left_norm += static_cast<double>(left[i]) * left[i];
                right_norm += static_cast<double>(right[i]) * right[i];
            }
            if (left_norm == 0.0 || right_norm == 0.0) return -1.0;
            return dot / std::sqrt(left_norm * right_norm);
        }

        void ValidateThresholds(double min_similarity, double min_margin) {
            if (!std::isfinite(min_similarity) || min_similarity < -1.0 || min_similarity > 1.0 ||
                !std::isfinite(min_margin) || min_margin < 0.0 || min_margin > 2.0) {
                throw std::invalid_argument("Classifier similarity thresholds are out of range");
            }
        }

    }  // namespace

    struct Classifier::Impl {
        struct Reference {
            std::string name;
            std::string normalized_name;
            std::vector<float> embedding;
        };

        std::unique_ptr<EmbeddingModel> model;
        Embedder embedder;
        std::vector<Reference> references;
        std::unordered_map<std::string, std::string> classification_cache;
        double min_similarity;
        double min_margin;
        std::mutex mutex;

        Impl(
            std::vector<std::string> names,
            Embedder embedding_function,
            double similarity_threshold,
            double margin_threshold)
            : embedder(std::move(embedding_function)),
              min_similarity(similarity_threshold),
              min_margin(margin_threshold) {
            ValidateThresholds(min_similarity, min_margin);
            if (!embedder) throw std::invalid_argument("Classifier embedder must be set");

            std::unordered_set<std::string> seen;
            for (auto& name : names) {
                auto first = name.find_first_not_of(" \t\r\n");
                if (first == std::string::npos) continue;
                auto last = name.find_last_not_of(" \t\r\n");
                name = name.substr(first, last - first + 1);
                auto normalized = NormalizeOperation(name);
                if (normalized.empty() || !seen.insert(normalized).second) continue;
                references.push_back({std::move(name), std::move(normalized), {}});
            }
            if (references.empty()) throw std::invalid_argument("Operation reference file is empty");

            for (auto& reference : references) {
                reference.embedding = embedder(reference.name);
                if (reference.embedding.empty()) {
                    throw std::runtime_error("Embedding model returned an empty operation embedding");
                }
            }
            const auto embedding_size = references.front().embedding.size();
            if (std::any_of(references.begin(), references.end(), [embedding_size](const Reference& reference) {
                    return reference.embedding.size() != embedding_size;
                })) {
                throw std::runtime_error("Operation embeddings have different sizes");
            }
        }

        Impl(
            const std::filesystem::path& operations_path,
            const std::filesystem::path& model_path,
            double similarity_threshold,
            double margin_threshold)
            : model(std::make_unique<EmbeddingModel>(model_path)),
              embedder([this](std::string_view text) { return model->GetEmbedding(text); }),
              min_similarity(similarity_threshold),
              min_margin(margin_threshold) {
            ValidateThresholds(min_similarity, min_margin);
            auto names = ReadOperations(operations_path);
            std::unordered_set<std::string> seen;
            for (auto& name : names) {
                const auto first = name.find_first_not_of(" \t\r\n");
                if (first == std::string::npos) continue;
                const auto last = name.find_last_not_of(" \t\r\n");
                name = name.substr(first, last - first + 1);
                auto normalized = NormalizeOperation(name);
                if (normalized.empty() || !seen.insert(normalized).second) continue;
                references.push_back({std::move(name), std::move(normalized), {}});
            }
            if (references.empty()) throw std::invalid_argument("Operation reference file is empty");

            for (auto& reference : references) reference.embedding = embedder(reference.name);
            const auto embedding_size = references.front().embedding.size();
            if (embedding_size == 0 ||
                std::any_of(references.begin(), references.end(), [embedding_size](const Reference& reference) {
                    return reference.embedding.size() != embedding_size;
                })) {
                throw std::runtime_error("Operation embeddings have invalid sizes");
            }
        }

        std::string Classify(std::string_view operation) {
            const auto normalized = NormalizeOperation(std::string(operation));
            if (normalized.empty()) return "unknown";

            std::lock_guard lock(mutex);
            if (const auto cached = classification_cache.find(normalized); cached != classification_cache.end()) {
                return cached->second;
            }

            for (const auto& reference : references) {
                if (normalized == reference.normalized_name) {
                    classification_cache.emplace(normalized, reference.name);
                    return reference.name;
                }
            }

            const auto query_embedding = embedder(operation);
            if (query_embedding.empty() || query_embedding.size() != references.front().embedding.size()) {
                classification_cache.emplace(normalized, "unknown");
                return "unknown";
            }

            double best_score = -2.0;
            double second_score = -2.0;
            const Reference* best = nullptr;
            for (const auto& reference : references) {
                const auto score = CosineSimilarity(query_embedding, reference.embedding);
                if (score > best_score) {
                    second_score = best_score;
                    best_score = score;
                    best = &reference;
                } else if (score > second_score) {
                    second_score = score;
                }
            }

            std::string result = "unknown";
            if (best != nullptr && best_score >= min_similarity &&
                (second_score < -1.0 || best_score - second_score >= min_margin)) {
                result = best->name;
            }
            classification_cache.emplace(normalized, result);
            return result;
        }
    };

    Classifier::Classifier(
        const std::filesystem::path& operations_path,
        const std::filesystem::path& model_path,
        double min_similarity,
        double min_margin)
        : impl_(std::make_unique<Impl>(operations_path, model_path, min_similarity, min_margin)) {}

    Classifier::Classifier(
        std::vector<std::string> reference_operations,
        Embedder embedder,
        double min_similarity,
        double min_margin)
        : impl_(std::make_unique<Impl>(
              std::move(reference_operations), std::move(embedder), min_similarity, min_margin)) {}

    Classifier::~Classifier() = default;
    Classifier::Classifier(Classifier&&) noexcept = default;
    Classifier& Classifier::operator=(Classifier&&) noexcept = default;

    std::string Classifier::Classify(std::string_view operation) {
        if (!impl_) throw std::logic_error("Classifier has been moved from");
        return impl_->Classify(operation);
    }

}  // namespace prices
