#include "modules/normalizer/normalizer.h"

#include <cctype>
#include <stdexcept>
#include <string>
#include <utility>

#include "modules/normalizer/conditions_parser.h"
#include "modules/normalizer/price_parser.h"

namespace prices {
    namespace {

        std::string NormalizeUnitText(std::string text) {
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
            replace_all("ё", "е");
            replace_all("\xC2\xA0", " ");
            replace_all(".", " ");
            replace_all(",", " ");
            replace_all("/", " ");
            replace_all("-", " ");
            replace_all("–", " ");
            replace_all("—", " ");

            std::string normalized;
            bool pending_space = false;
            for (const unsigned char byte : text) {
                if (byte < 0x80 && std::isspace(byte)) {
                    pending_space = !normalized.empty();
                    continue;
                }
                if (pending_space) normalized.push_back(' ');
                normalized.push_back(static_cast<char>(byte));
                pending_space = false;
            }
            return normalized;
        }

    }  // namespace

    Normalizer::Normalizer(
        const std::filesystem::path& operations_path,
        const std::filesystem::path& model_path)
        : classifier_(std::make_shared<Classifier>(operations_path, model_path)) {}

    Normalizer::Normalizer(std::shared_ptr<Classifier> classifier)
        : classifier_(std::move(classifier)) {
        if (!classifier_) throw std::invalid_argument("Normalizer requires a classifier");
    }

    std::string Normalizer::NormalizeUnit(std::string_view raw_unit) {
        const auto unit = NormalizeUnitText(std::string(raw_unit));
        if (unit.empty()) return "unknown";

        if (unit.find("обе челюст") != std::string::npos || unit.find("две челюст") != std::string::npos ||
            unit.find("2 челюст") != std::string::npos) {
            return "2 челюсти";
        }
        if (unit.find("одну челюст") != std::string::npos || unit.find("одна челюст") != std::string::npos ||
            unit.find("за челюст") != std::string::npos || unit.find("1 челюст") != std::string::npos) {
            return "1 челюсть";
        }
        if (unit.find("один зуб") != std::string::npos || unit.find("1 зуб") != std::string::npos ||
            unit.find("за зуб") != std::string::npos) {
            return "1 зуб";
        }
        if (unit.find("шт") != std::string::npos || unit.find("штук") != std::string::npos) {
            return "шт";
        }
        if (unit.find("прием") != std::string::npos) return "прием";
        if (unit == "час" || unit == "ч" || unit.find("за час") != std::string::npos) return "час";
        return "unknown";
    }

    Offer Normalizer::Normalize(
        const RawOffer& raw_offer,
        RawOfferId raw_offer_id,
        const Source& source) {
        const auto price = price_parser_.Parse(raw_offer.price);
        const auto conditions = conditions_parser_.Parse(raw_offer.conditions, raw_offer.operation, raw_offer.price);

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
