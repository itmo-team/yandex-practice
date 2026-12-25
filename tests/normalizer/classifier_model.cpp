#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "modules/normalizer/normalizer.h"

int main(int argc, char** argv) {
    if (argc != 4) {
        std::cerr << "Usage: normalizer-classifier-check <model.gguf> <training.json> <operations.json>\n";
        return 2;
    }
    if (!std::filesystem::is_regular_file(argv[1])) {
        std::cout << "Embedding model is not present; skipping classifier integration check.\n";
        return 77;
    }

    try {
        {
            prices::Classifier classifier(argv[2], argv[1]);
            const std::vector<std::pair<std::string_view, std::string_view>> examples{
                {"Установка металлических брекетов", "Установка брекетов из металла"},
                {"Установка керамических брекетов", "Установка керамической брекет-системы"},
                {"Установка сапфировых брекетов", "Поставить сапфировые брекеты"},
                {"Установка самолигирующих брекетов", "Установка безлигатурных брекетов"},
                {"Установка элайнеров", "Лечение на элайнерах"},
                {"Коррекция брекет-системы", "Плановая активация брекетов"},
                {"Замена дуги", "Смена ортодонтической дуги"},
                {"Фиксация ретейнера", "Установка несъёмного ретейнера"},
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

            for (auto unrelated : {"Лечение кариеса", "Снятие одного брекета"}) {
                const auto ranking = classifier.Rank(unrelated);
                if (ranking.candidates.size() != examples.size() || ranking.accepted_category) {
                    std::cerr << "Unexpected match for " << unrelated << '\n';
                    return 1;
                }
            }
        }

        // Separate catalog with no training examples. These queries are not in the file.
        prices::Normalizer normalizer(argv[3], argv[1]);
        prices::RawOffer raw;
        raw.operation = "Поменять насос";
        raw.price = "от 1,5 тыс. рублей";
        raw.unit = "за 1 шт.";
        raw.conditions = "Детали включены; дополнительная оплата 200 ₽";
        const auto offer = normalizer.Normalize(raw, 1, {});
        if (offer.group.operation != "Замена насоса" ||
            offer.group.composition != "with_materials" ||
            offer.conditions.surcharge.amount_kopecks != 20000 ||
            offer.lower_kopecks != 150000) {
            std::cerr << "Unexpected result for " << raw.operation << ": " << offer.group.operation
                      << ", " << offer.group.composition << '\n';
            return 1;
        }
        for (auto unrelated : {"Проверка двигателя", "Чистка ковра"}) {
            raw.operation = unrelated;
            const auto ranking = normalizer.RankOperations(raw.operation);
            if (ranking.candidates.empty() || ranking.accepted_category ||
                normalizer.Normalize(raw, 2, {}).group.operation != "unknown") {
                std::cerr << "Unexpected match for " << unrelated << '\n';
                return 1;
            }
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
