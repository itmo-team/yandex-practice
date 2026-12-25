#include "modules/normalizer/normalizer.h"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <limits>
#include <optional>
#include <regex>
#include <string>
#include <string_view>
#include <system_error>

namespace prices {
    namespace {

        std::string LowerRussian(std::string text) {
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

        std::optional<Kopecks> ParseAmount(std::string amount) {
            static const std::regex spaces(R"([ \t  ])");
            amount = std::regex_replace(amount, spaces, "");
            std::replace(amount.begin(), amount.end(), ',', '.');

            const auto dot = amount.find('.');
            std::string rubles_text = dot == std::string::npos ? amount : amount.substr(0, dot);
            std::string kopecks_text = dot == std::string::npos ? "" : amount.substr(dot + 1);
            if (rubles_text.empty()) rubles_text = "0";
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
                if (kopecks_error != std::errc{} ||
                    kopecks_end != kopecks_text.data() + kopecks_text.size()) {
                    return std::nullopt;
                }
            }

            constexpr auto max = std::numeric_limits<Kopecks>::max();
            if (rubles > (max - kopecks) / 100) return std::nullopt;
            return rubles * 100 + kopecks;
        }

        struct ParsedPrice {
            PriceType type{PriceType::kMissing};
            std::optional<Kopecks> lower;
            std::optional<Kopecks> upper;
        };

        ParsedPrice ParsePrice(std::string_view raw_price) {
            const auto text = LowerRussian(std::string(raw_price));
            if (text.empty()) return {};
            if (text.find("договор") != std::string::npos ||
                text.find("по запросу") != std::string::npos ||
                text.find("уточняйте") != std::string::npos) {
                return {PriceType::kNegotiated, std::nullopt, std::nullopt};
            }

            constexpr auto amount = R"((?:[0-9]{1,3}(?:[ \t  ][0-9]{3})+|[0-9]+)(?:[,.][0-9]{1,2})?)";
            static const std::regex from_to(
                std::string("от[ \\t  ]*(") + amount + ")[ \\t  ]*до[ \\t  ]*(" + amount + ")");
            static const std::regex range(
                std::string("(") + amount + ")[ \\t  ]*(?:-|–|—)[ \\t  ]*(" + amount + ")");
            static const std::regex from(std::string("от[ \\t  ]*(") + amount + ")");
            static const std::regex to(std::string("до[ \\t  ]*(") + amount + ")");
            static const std::regex exact(std::string("(") + amount + ")");

            std::smatch match;
            if (std::regex_search(text, match, from_to) || std::regex_search(text, match, range)) {
                const auto first = ParseAmount(match[1].str());
                const auto second = ParseAmount(match[2].str());
                if (first && second) {
                    return {PriceType::kRange, std::min(*first, *second), std::max(*first, *second)};
                }
                return {};
            }
            if (std::regex_search(text, match, from)) {
                const auto lower = ParseAmount(match[1].str());
                if (lower) return {PriceType::kFrom, lower, std::nullopt};
                return {};
            }
            if (std::regex_search(text, match, to)) {
                const auto upper = ParseAmount(match[1].str());
                if (upper) return {PriceType::kRange, std::nullopt, upper};
                return {};
            }
            if (text.find("бесплат") != std::string::npos) {
                const bool conditional = text.find("при услов") != std::string::npos ||
                    text.find("при заказ") != std::string::npos ||
                    text.find("при покупке") != std::string::npos;
                return {conditional ? PriceType::kConditionalZero : PriceType::kExact, 0, 0};
            }
            if (std::regex_search(text, match, exact)) {
                const auto value = ParseAmount(match[1].str());
                if (value) {
                    const bool conditional_zero = *value == 0 &&
                        (text.find("при услов") != std::string::npos ||
                         text.find("при заказ") != std::string::npos);
                    return {
                        conditional_zero ? PriceType::kConditionalZero : PriceType::kExact,
                        value,
                        value,
                    };
                }
            }
            return {};
        }

    }  // namespace

    Offer Normalizer::Normalize(
        const RawOffer& raw_offer,
        RawOfferId raw_offer_id,
        const Source& source) const {
        const auto price = ParsePrice(raw_offer.price);
        Offer offer;
        offer.key = {source.id, raw_offer.local_key};
        offer.raw_offer_id = raw_offer_id;
        offer.company_group = source.company_group;
        offer.group.city = source.city;
        offer.group.operation = raw_offer.operation;
        offer.group.unit = raw_offer.unit.empty() ? "unknown" : raw_offer.unit;
        offer.group.price_type = price.type;
        offer.lower_kopecks = price.lower;
        offer.upper_kopecks = price.upper;
        return offer;
    }

}  // namespace prices
