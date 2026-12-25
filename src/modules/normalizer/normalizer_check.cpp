#include "modules/normalizer/normalizer.h"

#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

    using namespace prices;

    void Require(bool condition, std::string_view message) {
        if (!condition) throw std::runtime_error(std::string(message));
    }

    void ExpectPrice(
        std::string_view input,
        PriceType type,
        std::optional<Kopecks> lower,
        std::optional<Kopecks> upper) {
        const auto actual = PriceParser{}.Parse(input);
        Require(actual.type == type, "price type did not match");
        Require(actual.lower_kopecks == lower, "lower price boundary did not match");
        Require(actual.upper_kopecks == upper, "upper price boundary did not match");
    }

    Classifier::Embedder TestEmbedder() {
        return [](std::string_view text) {
            if (text.find("metal") != std::string_view::npos) return std::vector<float>{1.0f, 0.0f, 0.0f};
            if (text.find("ceramic") != std::string_view::npos) return std::vector<float>{0.0f, 1.0f, 0.0f};
            if (text.find("ambiguous") != std::string_view::npos) {
                return std::vector<float>{0.7071067f, 0.7071067f, 0.0f};
            }
            if (text == "Установка металлических брекетов" ||
                text == "Установка брекетов из металла") return std::vector<float>{1.0f, 0.0f, 0.0f};
            if (text == "Снятие брекет-системы" || text == "Снять брекеты") {
                return std::vector<float>{0.0f, 1.0f, 0.0f};
            }
            if (text == "Лечение кариеса" || text == "Отбеливание зубов") {
                return std::vector<float>{0.0f, 0.0f, 1.0f};
            }
            return std::vector<float>{0.0f, 0.0f, 1.0f};
        };
    }

    std::shared_ptr<Classifier> TestClassifier() {
        return std::make_shared<Classifier>(
            std::vector<Classifier::TrainingExample>{
                {"Установка металлических брекетов", "Установка металлических брекетов"},
                {"Установка металлических брекетов", "Установка брекетов из металла"},
                {"Снятие брекет-системы", "Снятие брекет-системы"},
                {"Снятие брекет-системы", "Снять брекеты"},
                {"unknown", "Лечение кариеса"},
                {"unknown", "Отбеливание зубов"},
            },
            TestEmbedder(),
            0.20,
            0.08);
    }

    void TestPrices() {
        ExpectPrice("1 500,50 ₽", PriceType::kExact, 150050, 150050);
        ExpectPrice("от 35 000 руб.", PriceType::kFrom, 3500000, std::nullopt);
        ExpectPrice("до 1 500 ₽", PriceType::kRange, std::nullopt, 150000);
        ExpectPrice("1 000–2 000 ₽", PriceType::kRange, 100000, 200000);
        ExpectPrice("от 1000 руб. до 2000 руб.", PriceType::kRange, 100000, 200000);
        ExpectPrice("1\xC2\xA0" "500 руб.", PriceType::kExact, 150000, 150000);
        ExpectPrice("1,5 тыс. руб.", PriceType::kExact, 150000, 150000);
        ExpectPrice("Бесплатно при лечении", PriceType::kConditionalZero, 0, 0);
        ExpectPrice("0 ₽ при покупке", PriceType::kConditionalZero, 0, 0);
        ExpectPrice("Договорная", PriceType::kNegotiated, std::nullopt, std::nullopt);
        ExpectPrice("", PriceType::kMissing, std::nullopt, std::nullopt);
    }

    void TestUnits() {
        Require(Normalizer::NormalizeUnit("за одну челюсть") == "1 челюсть", "one jaw unit failed");
        Require(Normalizer::NormalizeUnit("обе челюсти") == "2 челюсти", "two jaw unit failed");
        Require(Normalizer::NormalizeUnit("за один зуб") == "1 зуб", "tooth unit failed");
        Require(Normalizer::NormalizeUnit("шт., штука, шт") == "шт", "piece unit failed");
        Require(Normalizer::NormalizeUnit("за приём") == "прием", "visit unit failed");
        Require(Normalizer::NormalizeUnit("за час") == "час", "hour unit failed");
        Require(Normalizer::NormalizeUnit("") == "unknown", "empty unit must be unknown");
    }

    void TestConditions() {
        const auto result = ConditionsParser{}.Parse(
            "Материалы включены; диагностика отдельно 1500 ₽; демонтаж включён; "
            "минимальный заказ 3000 ₽; дополнительная оплата 500 ₽; выезд не требуется");
        Require(result.parts.status == ConditionStatus::kIncluded, "materials status failed");
        Require(result.diagnostics.status == ConditionStatus::kPaidSeparately, "diagnostics status failed");
        Require(result.diagnostics.amount_kopecks == 150000, "diagnostics amount failed");
        Require(result.dismantling.status == ConditionStatus::kIncluded, "dismantling status failed");
        Require(result.visit.status == ConditionStatus::kNotApplicable, "visit status failed");
        Require(result.min_order.status == ConditionStatus::kApplies, "minimum order status failed");
        Require(result.min_order.amount_kopecks == 300000, "minimum order amount failed");
        Require(result.surcharge.status == ConditionStatus::kApplies, "surcharge status failed");
        Require(result.surcharge.amount_kopecks == 50000, "surcharge amount failed");

        const auto absent = ConditionsParser{}.Parse("");
        Require(absent.visit.status == ConditionStatus::kUnknown, "missing condition must remain unknown");
        Require(!absent.visit.amount_kopecks, "missing condition amount must remain empty");
    }

    void TestComposition() {
        const ConditionsParser parser;
        const auto materials = parser.Parse("Материалы включены");
        Require(parser.ParseComposition("Материалы включены", "", "", materials) == "with_materials",
                "with-materials composition failed");

        const auto separate = parser.Parse("Материалы оплачиваются отдельно");
        Require(parser.ParseComposition("Материалы оплачиваются отдельно", "", "", separate) == "service_only",
                "service-only composition failed");

        const auto no_conditions = parser.Parse("");
        Require(parser.ParseComposition("Полный курс лечения", "", "", no_conditions) == "full_package",
                "full-package composition failed");
        Require(parser.ParseComposition("Услуга", "", "", no_conditions) == "unknown",
                "unknown composition failed");
    }

    void TestClassification() {
        int embedding_calls = 0;
        Classifier classifier(
            std::vector<Classifier::TrainingExample>{
                {"metal", "metal reference"},
                {"metal", "metal alias"},
                {"ceramic", "ceramic reference"},
                {"ceramic", "ceramic alias"},
                {"unknown", "unknown reference"},
                {"unknown", "unknown alias"},
            },
            [&embedding_calls](std::string_view text) {
                ++embedding_calls;
                return TestEmbedder()(text);
            },
            0.20,
            0.10);
        Require(embedding_calls == 6, "every training example should be embedded once");
        Require(classifier.Classify("metal query") == "metal", "Ridge classification failed");
        Require(embedding_calls == 7, "query should be embedded by the model");
        Require(classifier.Classify("metal query") == "metal",
                "classification cache result failed");
        Require(embedding_calls == 7, "repeated classification should use its cache");
        Require(classifier.Classify("ambiguous overlap") == "unknown", "ambiguous service must be unknown");
        Require(classifier.Classify("unrelated query") == "unknown", "unknown class should win for other services");
    }

    void TestNormalize() {
        auto classifier = TestClassifier();
        Normalizer normalizer(std::move(classifier));
        const RawOffer raw{
            .page_snapshot_id = 17,
            .local_key = "metal-braces",
            .operation = "Установка металлических брекетов",
            .price = "от 35 000 руб.",
            .unit = "за одну челюсть",
            .conditions = "Материалы включены",
        };
        const Source source{
            .id = "source-1",
            .url = "https://example.invalid/prices",
            .city = "Москва",
            .company_group = "clinic-1",
            .discovery_method = "csv",
        };

        const auto offer = normalizer.Normalize(raw, 42, source);
        Require(offer.key.source_id == source.id, "source id was not preserved");
        Require(offer.key.local_key == raw.local_key, "local key was not preserved");
        Require(offer.raw_offer_id == 42, "raw offer id was not preserved");
        Require(offer.company_group == source.company_group, "company group was not preserved");
        Require(offer.group.city == "Москва", "city was not preserved");
        Require(offer.group.operation == "Установка металлических брекетов", "operation was not classified");
        Require(offer.group.unit == "1 челюсть", "unit was not normalized");
        Require(offer.group.price_type == PriceType::kFrom, "price type was not normalized");
        Require(offer.lower_kopecks == 3500000 && !offer.upper_kopecks, "price bounds were not normalized");
        Require(offer.group.composition == "with_materials", "service composition was not detected");
        Require(offer.conditions.parts.status == ConditionStatus::kIncluded, "conditions were not copied");
    }

    void TestInvalid() {
        const PriceParser parser;
        Require(parser.Parse("-500 ₽").type == PriceType::kMissing, "negative price must be rejected");
        Require(parser.Parse("10%").type == PriceType::kMissing, "percentage must not be treated as money");
        Require(parser.Parse("1 челюсть 30 000 ₽").lower_kopecks == 3000000,
                "quantity must not be treated as the price");
        Require(parser.Parse("2 000 ₽, диагностика бесплатно").lower_kopecks == 200000,
                "a secondary free service must not replace the main price");
        Require(!PriceParser::ParseMoneyAmount("not money"), "invalid money string must be rejected");

        bool rejected = false;
        try {
            (void)Classifier({}, TestEmbedder());
        } catch (const std::invalid_argument&) {
            rejected = true;
        }
        Require(rejected, "empty operation reference list must be rejected");
    }

    void Run(std::string_view group) {
        if (group == "prices") return TestPrices();
        if (group == "units") return TestUnits();
        if (group == "conditions") return TestConditions();
        if (group == "composition") return TestComposition();
        if (group == "classification") return TestClassification();
        if (group == "normalize") return TestNormalize();
        if (group == "invalid") return TestInvalid();
        throw std::invalid_argument("Unknown test group");
    }

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "Usage: normalizer-check <prices|units|conditions|composition|classification|normalize|invalid>\n";
        return 2;
    }
    try {
        Run(argv[1]);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
