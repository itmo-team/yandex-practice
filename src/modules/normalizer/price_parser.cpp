#include "modules/normalizer/price_parser.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <limits>
#include <regex>
#include <string>
#include <system_error>

namespace prices {
    namespace {

        std::string NormalizeText(std::string text) {
            const auto replace_all = [&text](const std::string& from, const std::string& to) {
                std::size_t position = 0;
                while ((position = text.find(from, position)) != std::string::npos) {
                    text.replace(position, from.size(), to);
                    position += to.size();
                }
            };
            replace_all("\xC2\xA0", " ");  // no-break space
            replace_all("\xE2\x80\xAF", " ");  // narrow no-break space
            replace_all("\xE2\x80\x89", " ");  // thin space
            replace_all("\xE2\x80\x93", "-");
            replace_all("\xE2\x80\x94", "-");
            replace_all("\xE2\x88\x92", "-");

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
            return text;
        }

        std::string Trim(std::string value) {
            const auto first = value.find_first_not_of(" \t\r\n");
            if (first == std::string::npos) return {};
            const auto last = value.find_last_not_of(" \t\r\n");
            return value.substr(first, last - first + 1);
        }

        const std::string& AmountPattern() {
            static const std::string pattern =
                R"((?:[0-9]{1,3}(?: [0-9]{3})+|[0-9]+)(?:[,.][0-9]{1,2})?(?:[ ]*(?:тыс\.?|тысяч(?:а|и|у)?))?)";
            return pattern;
        }

        const std::string& CurrencyPattern() {
            static const std::string pattern = R"((?:₽|руб(?:\.|ля|лей|ль)?|р\.))";
            return pattern;
        }

        std::string CapturedAmountPattern() {
            return "(" + AmountPattern() + ")";
        }

        struct PricePatterns {
            std::regex from_to;
            std::regex range;
            std::regex from;
            std::regex to;
            std::regex exact_with_currency;

            PricePatterns() {
                const auto amount = CapturedAmountPattern();
                const auto money_suffix = std::string("(?:[ \\t]*") + CurrencyPattern() + ")?";
                from_to = std::regex(
                    std::string(R"(от[ \t]*)") + amount + money_suffix + R"([ \t]*до[ \t]*)" + amount + money_suffix);
                range = std::regex(amount + money_suffix + R"([ \t]*-[ \t]*)" + amount + money_suffix);
                from = std::regex(std::string(R"(от[ \t]*)") + amount + money_suffix);
                to = std::regex(std::string(R"(до[ \t]*)") + amount + money_suffix);
                exact_with_currency = std::regex(amount + "[ \\t]*" + CurrencyPattern());
            }
        };

        const PricePatterns& GetPricePatterns() {
            static const PricePatterns patterns;
            return patterns;
        }

        std::optional<Kopecks> ParseAmountCore(std::string amount) {
            amount = Trim(std::move(amount));
            const auto lower = NormalizeText(amount);

            std::size_t multiplier = 1;
            const auto thousands = lower.find("тыс");
            if (thousands != std::string::npos) {
                multiplier = 1000;
                amount = amount.substr(0, thousands);
            } else {
                const auto thousands_word = lower.find("тысяч");
                if (thousands_word != std::string::npos) {
                    multiplier = 1000;
                    amount = amount.substr(0, thousands_word);
                }
            }

            amount.erase(std::remove(amount.begin(), amount.end(), ' '), amount.end());
            std::replace(amount.begin(), amount.end(), ',', '.');
            const auto dot = amount.find('.');
            std::string rubles_text = dot == std::string::npos ? amount : amount.substr(0, dot);
            std::string kopecks_text = dot == std::string::npos ? "" : amount.substr(dot + 1);
            if (rubles_text.empty()) return std::nullopt;
            if (kopecks_text.size() == 1) kopecks_text.push_back('0');

            std::int64_t rubles = 0;
            std::int64_t kopecks = 0;
            const auto [rubles_end, rubles_error] = std::from_chars(
                rubles_text.data(), rubles_text.data() + rubles_text.size(), rubles);
            if (rubles_error != std::errc{} || rubles_end != rubles_text.data() + rubles_text.size()) {
                return std::nullopt;
            }
            if (!kopecks_text.empty()) {
                const auto [kopecks_end, kopecks_error] = std::from_chars(
                    kopecks_text.data(), kopecks_text.data() + kopecks_text.size(), kopecks);
                if (kopecks_error != std::errc{} || kopecks_end != kopecks_text.data() + kopecks_text.size()) {
                    return std::nullopt;
                }
            }

            constexpr auto max = std::numeric_limits<Kopecks>::max();
            if (rubles > (max - kopecks) / 100) return std::nullopt;
            const auto base_kopecks = rubles * 100 + kopecks;
            if (base_kopecks > max / static_cast<Kopecks>(multiplier)) return std::nullopt;
            return base_kopecks * static_cast<Kopecks>(multiplier);
        }

        std::optional<Kopecks> ParseCapturedAmount(const std::smatch& match, std::size_t index) {
            return PriceParser::ParseMoneyAmount(match[index].str());
        }

        bool IsConditionalZero(const std::string& text, Kopecks value) {
            return value == 0 &&
                (text.find("при услов") != std::string::npos ||
                 text.find("при заказ") != std::string::npos ||
                 text.find("при покуп") != std::string::npos ||
                 text.find("при лечен") != std::string::npos);
        }

    }  // namespace

    std::optional<Kopecks> PriceParser::ParseMoneyAmount(std::string_view text) {
        auto normalized = NormalizeText(std::string(text));
        static const std::regex full_amount(
            std::string(R"(^[ \t]*)") + CapturedAmountPattern() + "[ \\t]*" + CurrencyPattern() +
                R"([ \t]*$)");
        static const std::regex amount_without_currency(
            std::string(R"(^[ \t]*)") + CapturedAmountPattern() + R"([ \t]*$)");
        std::smatch match;
        if (std::regex_match(normalized, match, full_amount) ||
            std::regex_match(normalized, match, amount_without_currency)) {
            return ParseAmountCore(match[1].str());
        }
        return std::nullopt;
    }

    ParsedPrice PriceParser::Parse(std::string_view raw_text) const {
        auto text = NormalizeText(std::string(raw_text));
        if (Trim(text).empty()) return {};

        if (text.find("договор") != std::string::npos ||
            text.find("по запросу") != std::string::npos ||
            text.find("уточняйте") != std::string::npos) {
            return {PriceType::kNegotiated, std::nullopt, std::nullopt};
        }

        const auto& patterns = GetPricePatterns();
        std::smatch match;
        if (std::regex_search(text, match, patterns.from_to)) {
            const auto first = ParseCapturedAmount(match, 1);
            const auto second = ParseCapturedAmount(match, 2);
            if (first && second) {
                return {PriceType::kRange, std::min(*first, *second), std::max(*first, *second)};
            }
            return {};
        }

        if (std::regex_search(text, match, patterns.range)) {
            if (match.position() > 0 && text[static_cast<std::size_t>(match.position() - 1)] == '-') return {};
            const auto first = ParseCapturedAmount(match, 1);
            const auto second = ParseCapturedAmount(match, 2);
            if (first && second) {
                return {PriceType::kRange, std::min(*first, *second), std::max(*first, *second)};
            }
            return {};
        }

        if (std::regex_search(text, match, patterns.from)) {
            const auto lower = ParseCapturedAmount(match, 1);
            if (lower) return {PriceType::kFrom, lower, std::nullopt};
            return {};
        }

        if (std::regex_search(text, match, patterns.to)) {
            const auto upper = ParseCapturedAmount(match, 1);
            if (upper) return {PriceType::kRange, std::nullopt, upper};
            return {};
        }

        // A money marker is required when a price appears inside a longer description.
        if (std::regex_search(text, match, patterns.exact_with_currency)) {
            auto prefix = static_cast<std::ptrdiff_t>(match.position());
            while (prefix > 0 && (text[static_cast<std::size_t>(prefix - 1)] == ' ' ||
                                  text[static_cast<std::size_t>(prefix - 1)] == '\t')) {
                --prefix;
            }
            if (prefix > 0 && text[static_cast<std::size_t>(prefix - 1)] == '-') return {};
            const auto value = ParseCapturedAmount(match, 1);
            if (value) {
                const auto type = IsConditionalZero(text, *value) ? PriceType::kConditionalZero : PriceType::kExact;
                return {type, value, value};
            }
            return {};
        }

        static const std::regex free_word(R"(бесплатн\w*)");
        if (std::regex_search(text, free_word)) {
            const bool conditional = text.find("при услов") != std::string::npos ||
                text.find("при заказ") != std::string::npos ||
                text.find("при покуп") != std::string::npos ||
                text.find("при лечен") != std::string::npos;
            return {conditional ? PriceType::kConditionalZero : PriceType::kExact, 0, 0};
        }

        // A bare number is accepted only when it is the complete input.
        if (const auto value = ParseMoneyAmount(text)) {
            const auto type = IsConditionalZero(text, *value) ? PriceType::kConditionalZero : PriceType::kExact;
            return {type, value, value};
        }
        return {};
    }

}  // namespace prices
