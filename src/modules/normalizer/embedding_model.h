#pragma once

#include <filesystem>
#include <memory>
#include <string_view>
#include <vector>

namespace prices {

    class EmbeddingModel {
        public:
            explicit EmbeddingModel(const std::filesystem::path& model_path);
            ~EmbeddingModel();

            EmbeddingModel(const EmbeddingModel&) = delete;
            EmbeddingModel& operator=(const EmbeddingModel&) = delete;
            EmbeddingModel(EmbeddingModel&&) noexcept;
            EmbeddingModel& operator=(EmbeddingModel&&) noexcept;

            std::vector<float> GetEmbedding(std::string_view text);

        private:
            struct Impl;
            std::unique_ptr<Impl> impl_;
    };

}  // namespace prices
