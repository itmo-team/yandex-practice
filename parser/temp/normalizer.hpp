#pragma once

#include "../src/text_utils.hpp"

#include <string>
#include <vector>

namespace normalizer {

struct OperationRule {
    std::string canonical;
    std::vector<std::string> any_keywords;
};

inline std::string normalize_operation(const std::string& raw_service, bool& matched_known) {
    std::string norm = text_utils::normalize_for_match(raw_service);
    matched_known = false;
    if (norm.empty()) return "unknown";

    // Частные правила перед общими (чтобы не перепутать удаление камня с удалением зуба)
    if ((norm.find("удален") != std::string::npos || norm.find("сняти") != std::string::npos) &&
        (norm.find("камн") != std::string::npos || norm.find("налет") != std::string::npos)) {
        matched_known = true;
        return "Гигиена полости рта";
    }
    if (norm.find("удален") != std::string::npos && norm.find("имплант") != std::string::npos) {
        matched_known = true;
        return "Удаление импланта";
    }
    if (norm.find("удален") != std::string::npos && norm.find("нерв") != std::string::npos) {
        matched_known = true;
        return "Лечение корневых каналов";
    }

    static const std::vector<OperationRule> kRules = {
        { "Удаление зуба", {
            "удаление зуба", "удаление зубов", "удаление корня", "удаление молочного",
            "удаление ретинирован", "удаление дистопирован", "удалить зуб", "экстракция",
            "удаление восьмер", "удаление зуба мудрости"
        }},
        { "Гигиена полости рта", {
            "гигиена", "профчистка", "профессиональная чистка", "чистка зубов",
            "air flow", "airflow", "ультразвуковая чистка", "фторирование"
        }},
        { "Рентгеновский снимок", {
            "рентген", "снимок", "оптг", "ортопантомограм", "томограф",
            "3d кт", "3d kt", "визиограф", "телерентгенограм", "трг"
        }},
        { "Установка коронки", {
            "коронк", "мостовид", "культевая вкладка", "керамическая вкладка"
        }},
        { "Лечение кариеса", {
            "кариес", "световая пломба", "пломбирован", "пломба", "клиновидный дефект"
        }},
        { "Лечение корневых каналов", {
            "пульпит", "периодонтит", "перелечивание", "корневых каналов", "эндодонт"
        }},
        { "Имплантация зубов", {
            "имплантац", "имплант", "all-on-4", "all-on-6", "синус-лифтинг", "формирователь десны"
        }},
        { "Установка виниров", {
            "винир", "люминир", "ультранир"
        }},
        { "Консультация стоматолога", {
            "консультац", "осмотр", "прием врача", "прием стоматолог"
        }},
        { "Отбеливание зубов", {
            "отбеливан", "zoom"
        }},
        { "Исправление прикуса", {
            "брекет", "элайнер", "прикус", "капп", "ретейнер"
        }},
        { "Протезирование зубов", {
            "протез"
        }},
        { "Реставрация зубов", {
            "реставрац", "наращиван"
        }},
        { "Лечение десен", {
            "десен", "пародонт", "гингивит", "кюретаж", "рецесс"
        }}
    };

    for (const auto& rule : kRules) {
        for (const auto& kw : rule.any_keywords) {
            if (norm.find(kw) != std::string::npos) {
                matched_known = true;
                return rule.canonical;
            }
        }
    }

    // Общий случай: если есть "удаление" без уточнения, но речь в стоматологии про зуб
    if (norm.find("удален") != std::string::npos && norm.find("зуб") != std::string::npos) {
        matched_known = true;
        return "Удаление зуба";
    }

    return text_utils::collapse_spaces(raw_service);
}

inline std::string detect_unit(const std::string& canonical_op,
                               const std::string& raw_service,
                               const std::string& raw_price,
                               const std::string& trailing_ctx) {
    std::string comb = text_utils::normalize_for_match(raw_service + " " + raw_price + " " + trailing_ctx);

    if (comb.find("1-3 зуб") != std::string::npos || comb.find("1–3 зуб") != std::string::npos) return "1-3 зуба";
    if (comb.find("две челюсти") != std::string::npos || comb.find("обе челюсти") != std::string::npos ||
        comb.find("2 челюст") != std::string::npos) {
        return "2 челюсти";
    }
    if (comb.find("челюст") != std::string::npos) return "1 челюсть";
    if (comb.find("полости рта") != std::string::npos || comb.find("полость рта") != std::string::npos) {
        return "полость рта";
    }
    if (comb.find("/ час") != std::string::npos || comb.find("за час") != std::string::npos ||
        comb.find("в час") != std::string::npos) {
        return "1 час";
    }
    if (comb.find("1 зуб") != std::string::npos || comb.find("одного зуба") != std::string::npos ||
        comb.find("за зуб") != std::string::npos || comb.find("/ зуб") != std::string::npos) {
        return "1 зуб";
    }
    if (comb.find("снимок") != std::string::npos || comb.find("снимка") != std::string::npos) return "1 снимок";

    // Эвристики по операции, если явная единица не написана рядом
    if (canonical_op == "Удаление зуба" || canonical_op == "Установка коронки" ||
        canonical_op == "Лечение кариеса" || canonical_op == "Лечение корневых каналов" ||
        canonical_op == "Установка виниров" || canonical_op == "Реставрация зубов") {
        return "1 зуб";
    }
    if (canonical_op == "Гигиена полости рта" || canonical_op == "Отбеливание зубов") {
        return "1 челюсть";
    }
    if (canonical_op == "Рентгеновский снимок") {
        if (comb.find("оптг") != std::string::npos || comb.find("кт") != std::string::npos) {
            return "1 челюсть";
        }
        return "1 снимок";
    }
    if (canonical_op == "Консультация стоматолога") return "1 приём";
    if (canonical_op == "Имплантация зубов") return "1 имплант";

    return "unknown";
}

inline std::string detect_conditions(const std::string& raw_service,
                                     const std::string& trailing_ctx,
                                     const std::string& price_type) {
    std::string comb = text_utils::normalize_for_match(raw_service + " " + trailing_ctx);
    std::vector<std::string> conds;

    if (comb.find("под ключ") != std::string::npos || comb.find("все включено") != std::string::npos) {
        conds.push_back("под ключ");
    }
    if (comb.find("анестез") != std::string::npos &&
        (comb.find("отдельно") != std::string::npos || comb.find("без ") != std::string::npos)) {
        conds.push_back("анестезия отдельно");
    }
    if (comb.find("диагностик") != std::string::npos && comb.find("отдельно") != std::string::npos) {
        conds.push_back("диагностика отдельно");
    }
    if (comb.find("коронк") != std::string::npos &&
        (comb.find("отдельно") != std::string::npos || comb.find("без коронк") != std::string::npos)) {
        conds.push_back("коронка отдельно");
    }
    if (comb.find("материал") != std::string::npos && comb.find("отдельно") != std::string::npos) {
        conds.push_back("материал отдельно");
    }
    if (comb.find("при лечении") != std::string::npos) {
        conds.push_back("при лечении в клинике");
    } else if (comb.find("при условии") != std::string::npos) {
        conds.push_back("при условии");
    }

    if (conds.empty()) {
        if (price_type == "ноль при условии") return "условие на странице";
        return "unknown";
    }

    std::string joined;
    for (size_t i = 0; i < conds.size(); ++i) {
        if (i > 0) joined += "; ";
        joined += conds[i];
    }
    return joined;
}

} // namespace normalizer