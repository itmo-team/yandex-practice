#pragma once

#include <filesystem>
#include <functional>
#include <memory>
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
            };

            // JSON format: an array of {"name": category, "examples": [phrases]} objects.
            // min_score and min_margin apply to Ridge scores; ridge_alpha controls L2 regularization.
            Classifier(
                const std::filesystem::path& examples_path,
                const std::filesystem::path& model_path,
                double min_score = 0.20,
                double min_margin = 0.05,
                double ridge_alpha = 1.0);

            // Allows deterministic classifier tests without a GGUF model.
            Classifier(
                std::vector<TrainingExample> training_examples,
                Embedder embedder,
                double min_score = 0.20,
                double min_margin = 0.05,
                double ridge_alpha = 1.0);

            ~Classifier();
            Classifier(const Classifier&) = delete;
            Classifier& operator=(const Classifier&) = delete;
            Classifier(Classifier&&) noexcept;
            Classifier& operator=(Classifier&&) noexcept;

            std::string Classify(std::string_view operation);

        private:
            struct Impl;
            std::unique_ptr<Impl> impl_;
    };

}  // namespace prices
