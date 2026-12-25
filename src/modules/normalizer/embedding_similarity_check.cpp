#include "modules/normalizer/embedding_model.h"

#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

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
        if (left_norm == 0.0 || right_norm == 0.0) {
            throw std::runtime_error("Model returned a zero embedding");
        }
        return dot / std::sqrt(left_norm * right_norm);
    }

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "Usage: normalizer-embedding-check <model.gguf>\n";
        return 2;
    }
    if (!std::filesystem::exists(argv[1])) {
        std::cout << "Embedding model is not present; skipping similarity check.\n";
        return 77;
    }

    try {
        prices::EmbeddingModel model(argv[1]);
        const auto display = model.GetEmbedding("Замена дисплея");
        const auto screen = model.GetEmbedding("Установка нового экрана");
        const auto battery = model.GetEmbedding("Замена аккумулятора");

        const auto display_screen = CosineSimilarity(display, screen);
        const auto display_battery = CosineSimilarity(display, battery);
        std::cout << "Замена дисплея <-> Установка нового экрана: " << display_screen << '\n'
                  << "Замена дисплея <-> Замена аккумулятора: " << display_battery << '\n';

        if (display_screen <= display_battery) {
            std::cerr << "Expected display and screen phrases to be more similar.\n";
            return 1;
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
