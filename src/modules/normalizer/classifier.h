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

            // These initial thresholds should be tuned against labeled parser output.
            // Production constructor: loads the operation reference file and GGUF once.
            Classifier(
                const std::filesystem::path& operations_path,
                const std::filesystem::path& model_path,
                double min_similarity = 0.55,
                double min_margin = 0.05);

            // Allows deterministic classifier tests without a GGUF model.
            Classifier(
                std::vector<std::string> reference_operations,
                Embedder embedder,
                double min_similarity = 0.55,
                double min_margin = 0.05);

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
