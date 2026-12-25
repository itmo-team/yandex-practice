#include "modules/normalizer/classifier.h"

#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "Usage: normalizer-classifier-check <model.gguf> <operation-examples.json>\n";
        return 2;
    }
    if (!std::filesystem::is_regular_file(argv[1])) {
        std::cout << "Embedding model is not present; skipping classifier integration check.\n";
        return 77;
    }

    try {
        prices::Classifier classifier(argv[2], argv[1]);
        const std::vector<std::pair<std::string_view, std::string_view>> examples{
            {"Установка металлических брекетов", "Установка брекетов из металла"},
            {"Установка керамических брекетов", "Установка керамической брекет-системы"},
            {"Установка сапфировых брекетов", "Поставить сапфировые брекеты"},
            {"Установка самолигирующих брекетов", "Установка безлигатурных брекетов"},
            {"Установка элайнеров", "Лечение на элайнерах"},
            {"Коррекция брекет-системы", "Плановая активация брекетов"},
            {"Замена дуги", "Смена дуги на брекетах"},
            {"Фиксация ретейнера", "Установка ретейнера"},
            {"Снятие брекет-системы", "Демонтаж брекетов"},
            {"Изготовление ретенционной капы", "Производство капы для ретенции"},
        };

        for (const auto& [expected, phrase] : examples) {
            const auto actual = classifier.Classify(phrase);
            std::cout << phrase << " -> " << actual << '\n';
            if (actual != expected) {
                std::cerr << "Expected category: " << expected << '\n';
                return 1;
            }
        }

        const auto unrelated = classifier.Classify("Лечение кариеса");
        std::cout << "Лечение кариеса -> " << unrelated << '\n';
        if (unrelated != "unknown") {
            std::cerr << "Unrelated service should be classified as unknown.\n";
            return 1;
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
