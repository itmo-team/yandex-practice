#include "modules/normalizer/conditions_parser.h"

#include <algorithm>
#include <array>
#include <regex>
#include <vector>

#include "modules/normalizer/price_parser.h"
#include "modules/normalizer/text.h"

namespace prices {
    namespace {

        // Each label represents a field in Conditions, regardless of the service category.
        struct Field {
                const char* label;
                Condition Conditions::*member;
        };

        constexpr Field fields[] = {
            {"материалы", &Conditions::parts},
            {"выезд", &Conditions::visit},
            {"диагностика", &Conditions::diagnostics},
            {"демонтаж", &Conditions::dismantling},
            {"минимальный заказ", &Conditions::min_order},
            {"доплата", &Conditions::surcharge},
        };

        std::vector<std::string> Clauses(std::string_view input) {
            std::string text(input);
            std::replace(text.begin(), text.end(), '\n', ';');
            text = NormalizeText(text);
            // Do not split the decimal part of an amount.
            static const std::regex separator(R"(;|,(?![0-9])|\. (?![0-9]|₽|руб)| и )");
            std::vector<std::string> result;
            for (std::sregex_token_iterator it(text.begin(), text.end(), separator, -1), end; it != end; ++it) {
                auto clause = NormalizeText(it->str());
                if (!clause.empty()) result.push_back(std::move(clause));
            }
            return result;
        }

        // Negation and payment status must survive even when two phrases have similar embeddings.
        ConditionStatus ReadStatus(std::string& subject) {
            static const std::regex predicate(
                R"((^| )(не требуется|не нуж(?:ен|на|но|ны)|не оплачивается|не включ[^ ]*|не входит|включ[^ ]*|входит|бесплатн[^ ]*|отдельно|платн[^ ]*|оплачива[^ ]* отдельно)( |$))");
            std::smatch match;
            if (!std::regex_search(subject, match, predicate)) return ConditionStatus::kUnknown;
            const auto term = match[2].str();
            const auto before = NormalizeText(match.prefix().str());
            subject = before.empty() ? NormalizeText(match.suffix().str()) : before;
            if (subject.ends_with(" не") || (term.starts_with("бесплатн") && match.suffix().str().starts_with("при "))) {
                subject.clear();
                return ConditionStatus::kUnknown;
            }
            if (term.starts_with("не треб") || term.starts_with("не нуж")) return ConditionStatus::kNotApplicable;
            if (term.starts_with("включ") || term == "входит" || term.starts_with("бесплатн") || term == "не оплачивается") {
                return ConditionStatus::kIncluded;
            }
            return ConditionStatus::kPaidSeparately;
        }

        Condition ReadCondition(const std::string& clause, std::string& subject) {
            Condition condition;
            subject = clause;
            const auto number = subject.find_first_of("0123456789");
            if (number != std::string::npos) {
                // A separated dash here is punctuation. Preserve a sign attached to the amount.
                const bool dash = std::string_view(clause).substr(0, number).ends_with(" - ");
                auto amount = std::string_view(clause);
                if (dash) amount.remove_prefix(number);
                const auto price = PriceParser{}.Parse(amount);
                if (price.type == PriceType::kExact) condition.amount_kopecks = price.lower_kopecks;
                subject.erase(number);
            }
            subject.erase(subject.find_last_not_of(" :-.,") + 1);
            condition.status = ReadStatus(subject);
            if (condition.status == ConditionStatus::kUnknown && condition.amount_kopecks) {
                condition.status = *condition.amount_kopecks == 0 ? ConditionStatus::kIncluded : ConditionStatus::kPaidSeparately;
            }
            return condition;
        }

    }  // namespace

    ConditionsParser::ConditionsParser(const Classifier& model) {
        std::vector<Classifier::TrainingExample> labels;
        for (const auto& field : fields) {
            const auto description = field.member == &Conditions::parts ? "материалы и детали" : field.label;
            labels.push_back({field.label, description});
        }
        subjects_ = model.WithLabels(std::move(labels), 0.75, 0.05);
    }

    Conditions ConditionsParser::Parse(
        std::string_view conditions,
        std::string_view operation,
        std::string_view price) const {
        Conditions result;
        std::array<bool, std::size(fields)> conflicts{};
        const auto read = [&](const std::string& clause, bool explicit_condition) {
            std::string subject;
            auto current = ReadCondition(clause, subject);
            if (subject.empty() || subject.starts_with("при ") || subject.starts_with("если ")) return;
            if (subject.starts_with("без ")) {
                subject.erase(0, std::string_view("без ").size());
                current.status = ConditionStatus::kNotApplicable;
            } else if (subject.starts_with("с ")) {
                subject.erase(0, std::string_view("с ").size());
                current.status = ConditionStatus::kIncluded;
            }
            if (current.status == ConditionStatus::kNotApplicable) current.amount_kopecks.reset();
            if (!explicit_condition && current.status == ConditionStatus::kUnknown) return;
            const auto label = subjects_ ? subjects_->Classify(subject) : subject;

            for (std::size_t i = 0; i < std::size(fields); ++i) {
                const auto& field = fields[i];
                if (label != field.label || conflicts[i]) continue;
                if (field.member == &Conditions::min_order || field.member == &Conditions::surcharge) {
                    if (current.status != ConditionStatus::kNotApplicable) current.status = ConditionStatus::kApplies;
                }
                if (current.status == ConditionStatus::kUnknown) return;
                auto& saved = result.*field.member;
                if ((saved.status != ConditionStatus::kUnknown && saved.status != current.status) ||
                    (saved.amount_kopecks && current.amount_kopecks && saved.amount_kopecks != current.amount_kopecks)) {
                    saved = {};
                    conflicts[i] = true;
                } else if (saved.status == ConditionStatus::kUnknown || current.amount_kopecks) {
                    saved = current;
                }
                return;
            }
        };

        for (const auto& clause : Clauses(conditions)) read(clause, true);
        // Only look at payment notes, never use the main operation's own price as a fee.
        for (const auto& clause : Clauses(operation)) {
            const auto qualifier = clause.rfind(" без ");
            const auto included = clause.rfind(" с ");
            if (qualifier != std::string::npos) {
                read(clause.substr(qualifier + 1), false);
            } else if (included != std::string::npos) {
                read(clause.substr(included + 1), false);
            } else if (clause.find_first_of("0123456789") == std::string::npos) {
                read(clause, false);
            }
        }
        auto notes = Clauses(price);
        for (std::size_t i = 1; i < notes.size(); ++i) read(notes[i], false);
        return result;
    }

    std::string ConditionsParser::ParseComposition(
        std::string_view conditions,
        std::string_view operation,
        std::string_view price,
        const Conditions& parsed_conditions) const {
        const auto parts = parsed_conditions.parts.status;
        static const std::regex package(R"((?:^|[ ,;])(?:полный (?:пакет|курс)|все включено)(?:[ ,;.]|$))");
        for (const auto input : {conditions, operation, price}) {
            const auto text = NormalizeText(input);
            if (text.find("не полный") != std::string::npos || text.find("не все включено") != std::string::npos) continue;
            if (std::regex_search(text, package)) {
                if (parts == ConditionStatus::kPaidSeparately || parts == ConditionStatus::kNotApplicable) return "unknown";
                return "full_package";
            }
        }
        if (parts == ConditionStatus::kIncluded) return "with_materials";
        if (parts == ConditionStatus::kPaidSeparately || parts == ConditionStatus::kNotApplicable) return "service_only";
        return "unknown";
    }
}  // namespace prices
