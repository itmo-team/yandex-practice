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
        Require(actual.type == type, "price type did not match for " + std::string(input));
        Require(actual.lower_kopecks == lower, "lower price boundary did not match");
        Require(actual.upper_kopecks == upper, "upper price boundary did not match");
    }

    Classifier::Embedder TestEmbedder() {
        return [](std::string_view text) {
            if (text == "доплата" || text == "дополнительная оплата") return std::vector<float>{1.0f, 0.0f, 0.0f};
            if (text == "материалы и детали" || text == "детали" || text == "материалами" || text == "материалов") {
                return std::vector<float>{0.0f, 1.0f, 0.0f};
            }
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
        ExpectPrice("Стоимость — 1 560 ₽", PriceType::kExact, 156000, 156000);
        ExpectPrice("Цена – от 500 руб.", PriceType::kFrom, 50000, std::nullopt);
        ExpectPrice("10 000 ₽ вместо 12 000 ₽", PriceType::kExact, 1000000, 1000000);
        ExpectPrice("Цена — 999,50 вместо 1 500 руб.", PriceType::kExact, 99950, 99950);
        for (auto invalid : {"-500 ₽", "− 500 ₽", "Цена − 500 ₽", "Стоимость -500 ₽", "Цена — -500 ₽", "10 000 ₽ 12 000 ₽", "вместо 12 000 ₽", "500 ₽ вместо 700 ₽ + 50 ₽"}) {
            ExpectPrice(invalid, PriceType::kMissing, std::nullopt, std::nullopt);
        }
        ExpectPrice("от 35 000 руб.", PriceType::kFrom, 3500000, std::nullopt);
        ExpectPrice("до 1 500 ₽", PriceType::kRange, std::nullopt, 150000);
        ExpectPrice("1 000–2 000 ₽", PriceType::kRange, 100000, 200000);
        ExpectPrice("от 1000 руб. до 2000 руб.", PriceType::kRange, 100000, 200000);
        ExpectPrice(
            "1\xC2\xA0"
            "500 руб.",
            PriceType::kExact, 150000, 150000);
        ExpectPrice("1,5 тыс. руб.", PriceType::kExact, 150000, 150000);
        ExpectPrice("Бесплатно при лечении", PriceType::kConditionalZero, 0, 0);
        ExpectPrice("0 ₽ при покупке", PriceType::kConditionalZero, 0, 0);
        ExpectPrice("Договорная", PriceType::kNegotiated, std::nullopt, std::nullopt);
        ExpectPrice("", PriceType::kMissing, std::nullopt, std::nullopt);
        ExpectPrice("₽ 1 500,01", PriceType::kExact, 150001, 150001);
        ExpectPrice("10,5–14 тыс. рублей", PriceType::kRange, 1050000, 1400000);
        ExpectPrice("от 300.000,50 до 350.000,50 ₽", PriceType::kRange, 30000050, 35000050);
        ExpectPrice("Бесплатно при ремонте", PriceType::kConditionalZero, 0, 0);
        ExpectPrice("0 ₽ при заказе от 5000 ₽", PriceType::kConditionalZero, 0, 0);
        ExpectPrice("92233720368547758,07 ₽", PriceType::kExact, INT64_MAX, INT64_MAX);
        for (auto invalid : {"от 10%", "от 1 до 2 часов", "700 ₽ + 50 ₽", "1–3 шт.", "92233720368547758,08 ₽", "99999999999999999 тыс. руб."}) {
            ExpectPrice(invalid, PriceType::kMissing, std::nullopt, std::nullopt);
        }
    }

    void TestUnits() {
        Require(Normalizer::NormalizeUnit("за одну челюсть") == "1 челюсть", "one jaw unit failed");
        Require(Normalizer::NormalizeUnit("обе челюсти") == "2 челюсти", "two jaw unit failed");
        Require(Normalizer::NormalizeUnit("за один зуб") == "1 зуб", "tooth unit failed");
        Require(Normalizer::NormalizeUnit("шт., штука, шт") == "шт", "piece unit failed");
        Require(Normalizer::NormalizeUnit("за приём") == "прием", "visit unit failed");
        for (auto unit : {"за час", "1ч", "1 ч", "/ 1 ч.", "за один час", "ч."}) {
            Require(Normalizer::NormalizeUnit(unit) == "час", "hour unit failed");
        }
        Require(Normalizer::NormalizeUnit("на 3 м²") == "3 м²", "unit prefix not removed");
        Require(Normalizer::NormalizeUnit("за 2 часа") == "2 ч", "hour count lost");
        Require(Normalizer::NormalizeUnit("1–3 часа") == "1-3 ч", "hour range lost");
        Require(Normalizer::NormalizeUnit("0,5ч") == "0.5 ч", "fractional hour lost");
        Require(Normalizer::NormalizeUnit("  ЗА 0,5 М²  ") == "0.5 м²", "fractional quantity lost");
        Require(Normalizer::NormalizeUnit("1 – 3 шт.") == "1-3 шт", "quantity range lost");
        Require(Normalizer::NormalizeUnit("/ 2км") == "2 км", "quantity not separated from unit");
        Require(Normalizer::NormalizeUnit("за один моточас") == "1 моточас", "arbitrary unit lost");
        Require(Normalizer::NormalizeUnit("1 пог. м") == "1 пог. м", "compound unit lost");
        Require(Normalizer::NormalizeUnit("") == "unknown", "empty unit must be unknown");
    }

    void TestConditions() {
        const ConditionsParser parser(*TestClassifier());
        const auto result = parser.Parse(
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

        const auto mixed = parser.Parse("Материалы включены и диагностика отдельно 1 500,50 ₽; выезд бесплатно");
        Require(mixed.visit.status == ConditionStatus::kIncluded, "free visit parsed as paid");
        Require(mixed.parts.status == ConditionStatus::kIncluded && !mixed.parts.amount_kopecks, "condition leaked across clauses");
        Require(mixed.diagnostics.amount_kopecks == 150050, "lost fractional amount");
        const auto negative = parser.Parse("Детали не включены, диагностика отдельно 1,5 тыс. руб.");
        Require(negative.parts.status == ConditionStatus::kPaidSeparately, "negation lost");
        Require(negative.diagnostics.amount_kopecks == 150000, "lost decimal multiplier");
        const auto conflict = parser.Parse("Материалы включены; материалы отдельно 120 ₽");
        Require(conflict.parts.status == ConditionStatus::kUnknown && !conflict.parts.amount_kopecks, "contradictory claims accepted");
        Require(!parser.Parse("Диагностика отдельно от 100 ₽").diagnostics.amount_kopecks, "lower bound treated as exact");
        const auto visit = parser.Parse("Выезд — 500 ₽");
        Require(visit.visit.amount_kopecks == 50000, "dash before a charge treated as a minus sign");
        Require(parser.Parse("Выезд бесплатный").visit.status == ConditionStatus::kIncluded, "free visit parsed as paid");
        Require(parser.Parse("Выезд платный").visit.status == ConditionStatus::kPaidSeparately, "paid visit not recognized");
        Require(parser.Parse("Выезд бесплатно при заказе").visit.status == ConditionStatus::kUnknown, "conditional free visit treated as included");
        const auto absent = ConditionsParser{}.Parse("");
        Require(absent.visit.status == ConditionStatus::kUnknown, "missing condition must remain unknown");
        Require(!absent.visit.amount_kopecks, "missing condition amount must remain empty");
    }

    void TestComposition() {
        const ConditionsParser parser(*TestClassifier());
        const auto materials = parser.Parse("Материалы включены");
        Require(parser.ParseComposition("Материалы включены", "", "", materials) == "with_materials", "with-materials composition failed");

        const auto separate = parser.Parse("Материалы оплачиваются отдельно");
        Require(parser.ParseComposition("Материалы оплачиваются отдельно", "", "", separate) == "service_only", "service-only composition failed");

        const auto inclusive = parser.Parse("", "Печать с материалами");
        Require(parser.ParseComposition("", "Печать с материалами", "", inclusive) == "with_materials", "inline materials failed");
        const auto exclusive = parser.Parse("", "Печать без материалов");
        Require(parser.ParseComposition("", "Печать без материалов", "", exclusive) == "service_only", "inline exclusion failed");
        const auto no_conditions = parser.Parse("");
        Require(parser.ParseComposition("Полный курс лечения", "", "", no_conditions) == "full_package", "full-package composition failed");
        Require(parser.ParseComposition("Не все включено", "", "", no_conditions) == "unknown", "negated package accepted");
        Require(parser.ParseComposition("Услуга", "", "", no_conditions) == "unknown", "unknown composition failed");
    }

    void TestClassification() {
        Classifier names({{"metal", "metal"}, {"ceramic", "ceramic"}}, TestEmbedder());
        const auto top = names.Rank("metal query");
        Require(top.score_kind == Classifier::ScoreKind::kCosineSimilarity, "unexpected score kind");
        Require(top.candidates.size() == 2, "ranking should include every configured operation");
        Require(top.candidates[0].category == "metal" && top.candidates[0].score == 1, "wrong first candidate");
        Require(top.candidates[1].category == "ceramic" && top.candidates[1].score == 0, "wrong second candidate");
        Require(top.accepted_category == "metal", "clear winner should be accepted");
        Require(names.Classify("metal query") == "metal", "cosine classifier failed");
        const auto tie = names.Rank("ambiguous");
        Require(tie.candidates.size() == 2 && tie.candidates[0].score == tie.candidates[1].score, "tied candidates were lost");
        Require(!tie.accepted_category, "tied ranking must stay unconfirmed");
        Require(names.Classify("ambiguous") == "unknown", "tie must not pick a category");
        const auto weak = names.Rank("unrelated");
        Require(weak.candidates.size() == 2 && !weak.accepted_category, "low scores must remain available for review");
        Require(names.Classify("unrelated") == "unknown", "low similarity must be rejected");
        Require(names.Classify("  CeRAMIC  ") == "ceramic", "exact label normalization failed");
        Require(names.Rank("  ").candidates.empty(), "empty input must produce an empty ranking");
        const Classifier single({{"metal", "metal"}}, TestEmbedder());
        Require(single.Rank("metal query").accepted_category == "metal", "single category should be accepted if close");
        Require(!single.Rank("unrelated").accepted_category, "single category should still use the score threshold");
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
        Require(embedding_calls == 4, "legacy unknown examples must be skipped");
        Require(classifier.Classify("metal query") == "metal", "Ridge classification failed");
        Require(embedding_calls == 5, "query should be embedded by the model");
        const auto ridge_top = classifier.Rank("metal query");
        Require(ridge_top.score_kind == Classifier::ScoreKind::kRidge, "Ridge must return its own score kind");
        Require(ridge_top.candidates.size() == 2, "legacy unknown class must be excluded from the ranking");
        Require(ridge_top.candidates.front().category == "metal", "wrong first Ridge candidate");
        Require(classifier.Classify("metal query") == "metal", "classification cache result failed");
        Require(embedding_calls == 5, "ranking and classification should share the cache");
        Require(classifier.Classify("ambiguous overlap") == "unknown", "ambiguous service must be unknown");
        Require(classifier.Classify("unrelated query") == "unknown", "unrelated query should fail the threshold");

        Classifier filtered({{"metal", "metal installation"}, {{}, "metal part", true}}, TestEmbedder(), 0.3);
        const auto rejected = filtered.Rank("metal spare part");
        Require(rejected.score_kind == Classifier::ScoreKind::kRidge, "negatives must participate in training");
        Require(rejected.candidates.size() == 1 && rejected.candidates.front().category == "metal", "negative example became an operation");
        Require(!rejected.accepted_category, "negative example should lower the automatic score");
        Require(filtered.Classify("metal") == "metal", "exact category lost");
        Require(filtered.Classify(" METAL installation ") == "metal", "explicit example lost");
        Require(filtered.Rank("metal installation").accepted_category == "metal", "ranking ignored explicit example");
        Classifier permissive({{"metal", "metal"}, {{}, "metal part", true}}, TestEmbedder(), 0.0);
        Require(permissive.Classify("metal part") == "unknown", "explicit negative accepted");
        Require(!permissive.Rank("Metal Part").accepted_category, "ranking ignored explicit negative");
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

        auto conditional = raw;
        conditional.price = "0 ₽";
        conditional.conditions = "при заказе от 5000 ₽";
        const auto zero = normalizer.Normalize(conditional, 43, source);
        Require(zero.group.price_type == PriceType::kConditionalZero && zero.lower_kopecks == 0, "external condition lost");
        Require(!zero.conditions.min_order.amount_kopecks, "threshold is not a confirmed minimum charge");
        auto price_note = raw;
        price_note.price = "2000 ₽, диагностика бесплатно";
        const auto note = normalizer.Normalize(price_note, 44, source);
        Require(note.lower_kopecks == 200000 && note.conditions.diagnostics.status == ConditionStatus::kIncluded, "price and note mixed");
        price_note.price = "1 000 ₽, доплата 200 ₽";
        const auto fee = normalizer.Normalize(price_note, 45, source);
        Require(fee.lower_kopecks == 100000 && fee.conditions.surcharge.amount_kopecks == 20000, "fee changed the price");
        price_note.price = "Стоимость — 10 000 ₽ вместо 12 000 ₽";
        price_note.unit = "1ч";
        const auto sale = normalizer.Normalize(price_note, 47, source);
        Require(sale.group.price_type == PriceType::kExact && sale.lower_kopecks == 1000000 && sale.upper_kopecks == sale.lower_kopecks, "old price used");
        Require(sale.group.unit == "час" && !sale.conditions.surcharge.amount_kopecks, "sale changed unit or fees");
        price_note.price = "1 000 ₽, 200 ₽";
        Require(normalizer.Normalize(price_note, 46, source).group.price_type == PriceType::kMissing, "unlabeled amount accepted as a fee");
    }

    void TestInvalid() {
        const PriceParser parser;
        Require(parser.Parse("-500 ₽").type == PriceType::kMissing, "negative price must be rejected");
        Require(parser.Parse("10%").type == PriceType::kMissing, "percentage must not be treated as money");
        Require(parser.Parse("1 челюсть 30 000 ₽").lower_kopecks == 3000000, "quantity must not be treated as the price");
        Require(parser.Parse("2 000 ₽, диагностика бесплатно").lower_kopecks == 200000, "a secondary free service must not replace the main price");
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
