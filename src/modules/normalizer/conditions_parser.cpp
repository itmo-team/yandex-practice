#include "modules/normalizer/conditions_parser.h"

#include "modules/normalizer/price_parser.h"

#include <algorithm>
#include <optional>
#include <regex>
#include <string>
#include <vector>

namespace prices {
    namespace {

        std::string Lower(std::string text) {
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
            replace_all("\xC2\xA0", " ");
            replace_all("\xE2\x80\xAF", " ");
            replace_all("\xE2\x80\x93", "-");
            replace_all("\xE2\x80\x94", "-");
            return text;
        }

        bool ContainsAny(const std::string& text, const std::vector<std::string>& terms) {
            return std::any_of(terms.begin(), terms.end(), [&text](const auto& term) {
                return text.find(term) != std::string::npos;
            });
        }

        Condition ParseFlagCondition(const std::string& text, const std::vector<std::string>& subject_terms) {
            Condition result;
            std::size_t subject_position = std::string::npos;
            for (const auto& subject : subject_terms) {
                const auto position = text.find(subject);
                if (position != std::string::npos && position < subject_position) subject_position = position;
            }
            if (subject_position == std::string::npos) return result;

            const auto previous_delimiter = text.find_last_of(";,\n.", subject_position);
            const auto begin = previous_delimiter == std::string::npos ? 0 : previous_delimiter + 1;
            auto end = text.find_first_of(";,\n.", subject_position);
            if (end == std::string::npos) end = std::min(text.size(), subject_position + 120);
            const auto context = text.substr(begin, end - begin);
            if (ContainsAny(context, {"не треб", "не предусмотр", "отсутствует", "не нужен"})) {
                result.status = ConditionStatus::kNotApplicable;
            } else if (ContainsAny(context, {"не включ", "не вход", "отдельно", "оплачивается", "платно"})) {
                result.status = ConditionStatus::kPaidSeparately;
            } else if (ContainsAny(context, {"включ", "входит", "бесплатн", "за счет клиники", "за счет компании"})) {
                result.status = ConditionStatus::kIncluded;
            }
            return result;
        }

        std::optional<Kopecks> FindAmountIn(const std::string& text) {
            static const std::regex money_token(
                R"(([0-9][0-9 ]*(?:[,.][0-9]{1,2})?(?:[ ]*тыс\.?)?[ ]*(?:₽|руб(?:\.|ля|лей|ль)?|р\.)))");
            std::smatch match;
            if (!std::regex_search(text, match, money_token)) return std::nullopt;
            return PriceParser::ParseMoneyAmount(match[1].str());
        }

        std::optional<Kopecks> FindAmountAfter(const std::string& text, const std::regex& phrase) {
            std::smatch match;
            if (!std::regex_search(text, match, phrase)) return std::nullopt;
            const auto end = static_cast<std::size_t>(match.position() + match.length());
            const auto remaining = text.substr(end, std::min<std::size_t>(text.size() - end, 100));
            return FindAmountIn(remaining);
        }

        std::optional<Kopecks> FindAmountAfterSubject(
            const std::string& text,
            const std::vector<std::string>& subject_terms) {
            std::size_t subject_position = std::string::npos;
            std::size_t subject_length = 0;
            for (const auto& subject : subject_terms) {
                const auto position = text.find(subject);
                if (position != std::string::npos && position < subject_position) {
                    subject_position = position;
                    subject_length = subject.size();
                }
            }
            if (subject_position == std::string::npos) return std::nullopt;
            const auto begin = subject_position + subject_length;
            auto end = text.find_first_of(";,\n.", begin);
            if (end == std::string::npos) end = std::min(text.size(), begin + 100);
            const auto remaining = text.substr(begin, end - begin);
            return FindAmountIn(remaining);
        }

        std::string Join(std::string_view first, std::string_view second, std::string_view third) {
            std::string text;
            text.reserve(first.size() + second.size() + third.size() + 2);
            text.append(first);
            text.push_back(' ');
            text.append(second);
            text.push_back(' ');
            text.append(third);
            return Lower(std::move(text));
        }

    }  // namespace

    Conditions ConditionsParser::Parse(
        std::string_view conditions,
        std::string_view operation,
        std::string_view price) const {
        (void)operation;
        (void)price;
        const auto text = Lower(std::string(conditions));
        Conditions result;
        const std::vector<std::string> parts_terms{"материал", "комплектующ", "расходник", "запчаст"};
        const std::vector<std::string> visit_terms{"выезд", "вызов специалист", "прием специалист"};
        const std::vector<std::string> diagnostics_terms{"диагност"};
        const std::vector<std::string> dismantling_terms{"демонтаж", "разбор конструкц"};
        result.parts = ParseFlagCondition(text, parts_terms);
        result.parts.amount_kopecks = FindAmountAfterSubject(text, parts_terms);
        result.visit = ParseFlagCondition(text, visit_terms);
        result.visit.amount_kopecks = FindAmountAfterSubject(text, visit_terms);
        result.diagnostics = ParseFlagCondition(text, diagnostics_terms);
        result.diagnostics.amount_kopecks = FindAmountAfterSubject(text, diagnostics_terms);
        result.dismantling = ParseFlagCondition(text, dismantling_terms);
        result.dismantling.amount_kopecks = FindAmountAfterSubject(text, dismantling_terms);

        static const std::regex min_order_phrase(R"(минимальн.{0,30}заказ)");
        if (std::regex_search(text, min_order_phrase)) {
            result.min_order.status = ConditionStatus::kApplies;
            result.min_order.amount_kopecks = FindAmountAfter(text, min_order_phrase);
        }

        static const std::regex surcharge_phrase(R"((доплат|надбавк|дополнительн))");
        if (std::regex_search(text, surcharge_phrase)) {
            result.surcharge.status = ConditionStatus::kApplies;
            result.surcharge.amount_kopecks = FindAmountAfter(text, surcharge_phrase);
        }
        return result;
    }

    std::string ConditionsParser::ParseComposition(
        std::string_view conditions,
        std::string_view operation,
        std::string_view price,
        const Conditions& parsed_conditions) const {
        const auto text = Join(conditions, operation, price);
        if (ContainsAny(text, {"полный пакет", "полный курс лечения", "все услуги и материалы", "всё включено", "все включено"})) {
            return "full_package";
        }
        if (parsed_conditions.parts.status == ConditionStatus::kIncluded ||
            ContainsAny(text, {"с материал", "включая материал", "материалы в комплекте"})) {
            return "with_materials";
        }
        if (parsed_conditions.parts.status == ConditionStatus::kPaidSeparately ||
            ContainsAny(text, {"только услуга", "только работа", "без материал"})) {
            return "service_only";
        }
        return "unknown";
    }

}  // namespace prices
