#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace prices {

    class Classifier {
        public:
            using Embedder = std::function<std::vector<float>(std::string_view)>;

            struct TrainingExample {
                    std::string category;
                    std::string text;
                    bool negative = false;
            };

            enum class ScoreKind { kCosineSimilarity,
                                   kRidge };

            struct Candidate {
                    std::string category;
                    double score;
            };

            struct Ranking {
                    std::vector<Candidate> candidates;
                    std::optional<std::string> accepted_category;
                    ScoreKind score_kind;
            };

            // A JSON list of names uses cosine similarity. Labeled examples enable Ridge.
            // A catalog can also specify negative_examples and min_score.
            Classifier(
                const std::filesystem::path& examples_path,
                const std::filesystem::path& model_path,
                std::optional<double> min_score = std::nullopt,
                double min_margin = 0.05,
                double ridge_alpha = 1.0);

            // Allows deterministic classifier tests without a GGUF model.
            Classifier(
                std::vector<TrainingExample> training_examples,
                Embedder embedder,
                std::optional<double> min_score = std::nullopt,
                double min_margin = 0.05,
                double ridge_alpha = 1.0);

            ~Classifier();
            Classifier(const Classifier&) = delete;
            Classifier& operator=(const Classifier&) = delete;
            Classifier(Classifier&&) noexcept;
            Classifier& operator=(Classifier&&) noexcept;

            // Candidates are sorted by score. An exact label or a sufficiently clear
            // winner is accepted for automatic use. Scores are not probabilities.
            Ranking Rank(std::string_view operation) const;
            std::string Classify(std::string_view operation) const;
            Classifier WithLabels(std::vector<TrainingExample> labels, double min_similarity, double min_margin) const;

        private:
            struct Impl;
            std::unique_ptr<Impl> impl_;
    };

}  // namespace prices
