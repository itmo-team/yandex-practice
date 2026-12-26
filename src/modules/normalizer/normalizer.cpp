#include "modules/normalizer/normalizer.h"

#include <algorithm>
#include <regex>
#include <stdexcept>
#include <utility>

#include "modules/normalizer/text.h"

namespace prices {
    namespace {

        // A second amount is only a fee if a payment condition accounts for it.
        bool HasCharge(const Conditions& conditions, Kopecks amount) {
            for (const auto& charge : {conditions.parts, conditions.visit, conditions.diagnostics, conditions.dismantling, conditions.min_order, conditions.surcharge}) {
                if (charge.amount_kopecks == amount) return true;
            }
            return false;
        }

    }  // namespace

    Normalizer::Normalizer(
        const std::filesystem::path& operations_path,
        const std::filesystem::path& model_path)
        : Normalizer(std::make_shared<Classifier>(operations_path, model_path)) {}

    Normalizer::Normalizer(std::shared_ptr<Classifier> classifier)
        : classifier_(std::move(classifier)) {
        if (!classifier_) throw std::invalid_argument("Normalizer requires a classifier");
        conditions_parser_ = ConditionsParser(*classifier_);
    }

    std::string Normalizer::NormalizeUnit(std::string_view raw_unit) {
        auto unit = NormalizeText(raw_unit);
        if (unit.starts_with("за ") || unit.starts_with("на ")) unit.erase(0, unit.find(' ') + 1);
        if (unit.starts_with("/")) unit.erase(0, 1);
        unit = NormalizeText(unit);

        // Accept an abbreviation followed by matching expansions, such as "шт., штука".
        const auto separator = unit.find("., ");
        if (separator != std::string::npos) {
            const auto abbreviation = unit.substr(0, separator);
            auto rest = std::string_view(unit).substr(separator + 3);
            while (!rest.empty()) {
                if (!rest.starts_with(abbreviation)) return "unknown";
                const auto comma = rest.find(", ");
                if (comma == std::string_view::npos) break;
                rest.remove_prefix(comma + 2);
            }
            unit = abbreviation;
        }
        while (unit.ends_with('.') || unit.ends_with(' ')) unit.pop_back();

        // Normalize the quantity independently of what is being measured.
        static const std::regex one(R"(^(?:один|одна|одну|одно) )");
        static const std::regex two(R"(^(?:два|две|оба|обе) )");
        unit = std::regex_replace(unit, one, "1 ");
        unit = std::regex_replace(unit, two, "2 ");
        static const std::regex quantity(R"(^([0-9]+(?:[.,][0-9]+)?)(?: *- *([0-9]+))? *([^ 0-9.,-].*)$)");
        std::smatch match;
        std::string count;
        if (std::regex_match(unit, match, quantity)) {
            count = match[1].str();
            std::replace(count.begin(), count.end(), ',', '.');
            if (match[2].matched) count += "-" + match[2].str();
            unit = match[3].str();
        }
        if (unit.find_first_not_of(" 0123456789.,-+/") == std::string::npos) return "unknown";
        if (unit == "ч" || unit == "час" || unit == "часа" || unit == "часов") {
            if (count.empty() || count == "1") return "час";
            unit = "ч";
        }
        return count.empty() ? unit : count + " " + unit;
    }

    Classifier::Ranking Normalizer::RankOperations(std::string_view operation) const {
        return classifier_->Rank(operation);
    }

    Offer Normalizer::Normalize(
        const RawOffer& raw_offer,
        RawOfferId raw_offer_id,
        const Source& source) {
        auto price = price_parser_.Parse(raw_offer.price, raw_offer.conditions);
        const auto conditions = conditions_parser_.Parse(raw_offer.conditions, raw_offer.operation, raw_offer.price);

        // Recover "1 000 ₽, <payment condition> 200 ₽" without adding the charge.
        const std::string_view text = raw_offer.price;
        const auto split = std::min(text.find(", "), text.find(';'));
        if (price.type == PriceType::kMissing && split != std::string_view::npos) {
            const auto note = text.substr(split + 1);
            const auto extra = price_parser_.Parse(note);
            if (extra.type == PriceType::kExact && extra.lower_kopecks &&
                HasCharge(conditions_parser_.Parse(note), *extra.lower_kopecks)) {
                price = price_parser_.Parse(text.substr(0, split), raw_offer.conditions);
            }
        }

        Offer offer;
        offer.key = {source.id, raw_offer.local_key};
        offer.raw_offer_id = raw_offer_id;
        offer.company_group = source.company_group;
        offer.group.city = source.city;
        offer.group.operation = classifier_->Classify(raw_offer.operation);
        offer.group.unit = NormalizeUnit(raw_offer.unit);
        offer.group.price_type = price.type;
        offer.group.composition = conditions_parser_.ParseComposition(
            raw_offer.conditions, raw_offer.operation, raw_offer.price, conditions);
        offer.lower_kopecks = price.lower_kopecks;
        offer.upper_kopecks = price.upper_kopecks;
        offer.conditions = conditions;
        return offer;
    }

}  // namespace prices
