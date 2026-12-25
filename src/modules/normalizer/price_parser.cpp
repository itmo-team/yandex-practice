#include "modules/normalizer/price_parser.h"

#include <cctype>
#include <charconv>
#include <regex>
#include <string>

#include "modules/normalizer/text.h"

namespace prices {
    namespace {

        // One amount captures the currency prefix, digits, multiplier and currency suffix.
        const std::string kCurrency = R"((?:₽|руб(?:лей|ля|ль|\.)?|р\.?|rub|rur))";
        const std::string kAmount =
            "(?:(" + kCurrency +
            ") ?)?"
            R"(([0-9]{1,3}(?:\.[0-9]{3}){1,5}(?:,[0-9]{1,2})?|)"
            R"([0-9]{1,3}(?:,[0-9]{3}){1,5}(?:\.[0-9]{1,2})?|)"
            R"((?:[0-9]{1,3}(?: [0-9]{3}){1,5}|[0-9]{1,17})(?:[,.][0-9]{1,2})?))"
            R"((?: ?(тысяч(?:а|и|у)?|тыс\.?|т\. ?р\.))?)"
            "(?: ?(" +
            kCurrency + "))?";

        struct Amount {
                std::string digits;
                bool thousands;
                bool currency;

                bool HasMarker() const {
                    return currency || thousands;
                }

                std::optional<Kopecks> ToKopecks() const {
                    // Appending decimal zeros before conversion lets from_chars check the full sum.
                    std::string number = digits;
                    const auto point = number.find_last_of(",.");
                    std::size_t fraction = 0;
                    if (point != std::string::npos && number.size() - point <= 3) {
                        fraction = number.size() - point - 1;
                    }
                    std::erase_if(number, [](char c) { return c == ' ' || c == ',' || c == '.'; });
                    number.append((thousands ? 5 : 2) - fraction, '0');

                    Kopecks value = 0;
                    const auto result = std::from_chars(number.data(), number.data() + number.size(), value);
                    if (result.ec != std::errc{}) return std::nullopt;
                    return value;
                }
        };

        Amount ReadAmount(const std::smatch& match, std::size_t first) {
            return {match[first + 1].str(), match[first + 2].matched, match[first].matched || match[first + 3].matched};
        }

        bool HasCondition(const std::string& text) {
            static const std::regex condition(R"((?:^|[ (;,])(?:при|если|в случае) )");
            return std::regex_search(text, condition);
        }

        ParsedPrice ParseExpression(const std::smatch& match, bool standalone) {
            // Group 1 holds the bound ("от"/"до"), then four groups per amount.
            auto first = ReadAmount(match, 2);
            const auto second = ReadAmount(match, 6);

            // Bare numbers are prices only in a standalone price field.
            if (!standalone && !first.HasMarker() && !second.HasMarker()) return {};

            // In "1,5–2 тыс. руб." the multiplier applies to both endpoints.
            if (second.thousands && !first.HasMarker()) first.thousands = true;
            const auto lower = first.ToKopecks();
            if (!lower) return {};

            if (!second.digits.empty()) {
                const auto upper = second.ToKopecks();
                if (!upper || *lower > *upper || match[1] == "до") return {};
                return {PriceType::kRange, lower, upper};
            }
            if (match[1] == "от") return {PriceType::kFrom, lower, std::nullopt};
            if (match[1] == "до") return {PriceType::kRange, std::nullopt, lower};
            return {PriceType::kExact, lower, lower};
        }

    }  // namespace

    std::optional<Kopecks> PriceParser::ParseMoneyAmount(std::string_view text) {
        static const std::regex amount(kAmount);
        const auto normalized = NormalizeText(text);
        std::smatch match;
        if (!std::regex_match(normalized, match, amount)) return std::nullopt;
        return ReadAmount(match, 1).ToKopecks();
    }

    ParsedPrice PriceParser::Parse(std::string_view raw_text, std::string_view conditions) const {
        auto text = NormalizeText(raw_text);
        if (text.empty()) return {};

        // A spaced dash after a price label is punctuation. Keep signs on amounts.
        if (text.starts_with("стоимость - ") || text.starts_with("цена - ")) {
            if (raw_text.find("−") != std::string_view::npos) return {};
            text.erase(0, text.find(" - ") + 3);
        }

        // Only discard an explicitly marked old price, never a second unlabeled amount.
        constexpr std::string_view instead = " вместо ";
        if (text.starts_with("вместо ")) return {};
        if (const auto split = text.find(instead); split != std::string::npos) {
            const auto old_price = std::string_view(text).substr(split + instead.size());
            if (!ParseMoneyAmount(old_price)) return {};
            text.resize(split);
        }

        static const std::regex free_price(R"((?:^| )бесплатн(?:о|а|ый|ое|ая|ые)?(?: |$|[.,;]))");
        std::smatch free_match;
        const bool free = std::regex_search(text, free_match, free_price) && text.find("не бесплатн") == std::string::npos;

        // A purchase threshold after "бесплатно при ..." is not the price of the service.
        if (free && HasCondition(text) &&
            (text.starts_with("при ") || text.find_first_of("0123456789") >= static_cast<std::size_t>(free_match.position()))) {
            return {PriceType::kConditionalZero, 0, 0};
        }

        static const std::regex expression(
            R"((?:^|[ (;:=/+-])(?:(от|до) ?)?)" + kAmount + "(?: ?(?:-|до) ?" + kAmount +
            ")?"
            R"((?=$|[ )/;:+*-]|[,.](?: |$)))");

        ParsedPrice result;
        for (std::sregex_iterator it(text.begin(), text.end(), expression), end; it != end; ++it) {
            const auto& match = *it;
            const auto before = std::string_view(text).substr(0, match.position());
            const auto after = std::string_view(text).substr(match.position() + match.length());
            if (before.ends_with('%') || before.ends_with("скидка") || after.starts_with(" %")) {
                continue;
            }

            const bool standalone = before.empty() && (after.empty() || (text.starts_with("0 ") && HasCondition(text)));
            const auto candidate = ParseExpression(match, standalone);
            if (candidate.type == PriceType::kMissing) continue;
            if (result.type != PriceType::kMissing) return {};
            const char start = *match[0].first;
            if (before.ends_with('-') || before.ends_with('+') || start == '-' || start == '+' ||
                (!before.empty() && std::isdigit(static_cast<unsigned char>(before.back())))) {
                return {};
            }
            if (candidate.type == PriceType::kExact && candidate.lower_kopecks == 0 && HasCondition(text)) {
                return {PriceType::kConditionalZero, 0, 0};
            }
            result = candidate;
        }
        if ((result.type == PriceType::kExact && result.lower_kopecks == 0) ||
            (result.type == PriceType::kMissing && free)) {
            const bool conditional = HasCondition(text) || HasCondition(NormalizeText(conditions));
            return {conditional ? PriceType::kConditionalZero : PriceType::kExact, 0, 0};
        }
        if (result.type != PriceType::kMissing) return result;

        static const std::regex negotiated(R"((?:^| )(?:договорная|по договоренности|по запросу|по согласованию|уточняйте)(?: |$|[.,;]))");
        if (std::regex_search(text, negotiated)) {
            return {PriceType::kNegotiated, std::nullopt, std::nullopt};
        }
        return {};
    }

}  // namespace prices
