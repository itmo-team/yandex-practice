#include "modules/analytics/analytics.h"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace {

    int g_failures = 0;

    void Check(bool cond, const char* expr, int line) {
        if (!cond) {
            std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
            ++g_failures;
        }
    }

    void CheckNear(double a, double b, double eps, const char* expr, int line) {
        if (std::fabs(a - b) > eps) {
            std::cerr << "[FAIL] line " << line << ": " << expr
                      << " (got " << a << ", expected " << b << ")\n";
            ++g_failures;
        }
    }

#define EXPECT_TRUE(x) Check((x), #x, __LINE__)
#define EXPECT_EQ(a, b) Check((a) == (b), #a " == " #b, __LINE__)
#define EXPECT_NEAR(a, b) CheckNear((a), (b), 1e-6, #a " ~= " #b, __LINE__)

    prices::GroupKey MakeGroup(std::string city, std::string operation, std::string unit, prices::PriceType price_type, std::string composition = "работа") {
        prices::GroupKey g;
        g.city = std::move(city);
        g.operation = std::move(operation);
        g.unit = std::move(unit);
        g.price_type = price_type;
        g.composition = std::move(composition);
        return g;
    }

    prices::Offer MakeOffer(std::string source_id, std::string local_key, std::string company_group, prices::GroupKey group, std::optional<prices::Kopecks> lower, std::optional<prices::Kopecks> upper = std::nullopt) {
        prices::Offer o;
        o.key.source_id = std::move(source_id);
        o.key.local_key = std::move(local_key);
        o.company_group = std::move(company_group);
        o.group = std::move(group);
        o.lower_kopecks = lower;
        o.upper_kopecks = upper;
        return o;
    }

    // 1. Точный расчёт медианы и p25/p75 (нечётное и чётное количество значений)
    void Test1_ExactQuantilesOddAndEven() {
        prices::Analytics analytics;
        auto g_odd = MakeGroup("Москва", "Замена ТЭНа", "1 услуга", prices::PriceType::kExact);
        auto g_even = MakeGroup("Москва", "Замена насоса", "1 услуга", prices::PriceType::kExact);

        std::vector<prices::Offer> offers = {
            MakeOffer("s1", "1", "c1", g_odd, 50000),
            MakeOffer("s2", "1", "c2", g_odd, 10000),
            MakeOffer("s3", "1", "c3", g_odd, 30000),
            MakeOffer("s4", "1", "c4", g_odd, 20000),
            MakeOffer("s5", "1", "c5", g_odd, 40000),

            MakeOffer("s1", "2", "c1", g_even, 40000),
            MakeOffer("s2", "2", "c2", g_even, 10000),
            MakeOffer("s3", "2", "c3", g_even, 20000),
            MakeOffer("s4", "2", "c4", g_even, 30000),
        };

        auto stats = analytics.Calculate(1, offers, {g_odd, g_even});
        EXPECT_EQ(stats.size(), static_cast<std::size_t>(2));

        EXPECT_EQ(stats[0].offer_count, static_cast<std::size_t>(5));
        EXPECT_EQ(stats[0].company_count, static_cast<std::size_t>(5));
        EXPECT_TRUE(stats[0].p25_kopecks.has_value());
        EXPECT_TRUE(stats[0].median_kopecks.has_value());
        EXPECT_TRUE(stats[0].p75_kopecks.has_value());
        if (stats[0].p25_kopecks && stats[0].median_kopecks && stats[0].p75_kopecks) {
            EXPECT_NEAR(*stats[0].p25_kopecks, 20000.0);
            EXPECT_NEAR(*stats[0].median_kopecks, 30000.0);
            EXPECT_NEAR(*stats[0].p75_kopecks, 40000.0);
        }

        EXPECT_EQ(stats[1].offer_count, static_cast<std::size_t>(4));
        EXPECT_EQ(stats[1].company_count, static_cast<std::size_t>(4));
        if (stats[1].p25_kopecks && stats[1].median_kopecks && stats[1].p75_kopecks) {
            EXPECT_NEAR(*stats[1].p25_kopecks, 17500.0);
            EXPECT_NEAR(*stats[1].median_kopecks, 25000.0);
            EXPECT_NEAR(*stats[1].p75_kopecks, 32500.0);
        }
    }

    // 2. Предложения с unit = unknown учитываются отдельно и не попадают в сопоставимую группу
    void Test2_UnknownUnitSeparatedFromComparable() {
        prices::Analytics analytics;
        auto g_known = MakeGroup("СПб", "Удаление зуба", "1 зуб", prices::PriceType::kExact);
        auto g_unknown = MakeGroup("СПб", "Удаление зуба", "unknown", prices::PriceType::kExact);
        auto g_empty_unit = MakeGroup("СПб", "Удаление зуба", "", prices::PriceType::kExact);

        std::vector<prices::Offer> offers = {
            MakeOffer("s1", "1", "c1", g_known, 300000),
            MakeOffer("s2", "1", "c2", g_known, 500000),
            MakeOffer("s3", "1", "c3", g_unknown, 100000),
            MakeOffer("s4", "1", "c4", g_empty_unit, 900000),
        };

        auto stats = analytics.Calculate(1, offers, {g_known, g_unknown});
        EXPECT_EQ(stats.size(), static_cast<std::size_t>(2));

        // Сопоставимая группа содержит только c1 и c2
        EXPECT_EQ(stats[0].offer_count, static_cast<std::size_t>(2));
        EXPECT_EQ(stats[0].company_count, static_cast<std::size_t>(2));
        EXPECT_TRUE(stats[0].median_kopecks.has_value());
        if (stats[0].median_kopecks) {
            EXPECT_NEAR(*stats[0].median_kopecks, 400000.0);
        }

        // Группа unknown считает c3 и c4 ("" склеено с "unknown"), но без общих квантилей
        EXPECT_EQ(stats[1].group.unit, std::string("unknown"));
        EXPECT_EQ(stats[1].offer_count, static_cast<std::size_t>(2));
        EXPECT_EQ(stats[1].company_count, static_cast<std::size_t>(2));
        EXPECT_TRUE(!stats[1].median_kopecks.has_value());
        EXPECT_TRUE(!stats[1].p25_kopecks.has_value());
        EXPECT_TRUE(!stats[1].p75_kopecks.has_value());
    }

    // 3. Предложения с composition = unknown учитываются отдельно (включая регистр "Unknown")
    void Test3_UnknownCompositionSeparatedFromComparable() {
        prices::Analytics analytics;
        auto g_work = MakeGroup("СПб", "Замена ТЭНа", "1 услуга", prices::PriceType::kExact, "работа");
        auto g_unknown_comp = MakeGroup("СПб", "Замена ТЭНа", "1 услуга", prices::PriceType::kExact, "unknown");
        auto g_upper_unknown = MakeGroup("СПб", "Замена ТЭНа", "1 услуга", prices::PriceType::kExact, "Unknown");

        std::vector<prices::Offer> offers = {
            MakeOffer("s1", "1", "c1", g_work, 150000),
            MakeOffer("s2", "1", "c2", g_unknown_comp, 350000),
            MakeOffer("s3", "1", "c3", g_upper_unknown, 400000),
        };

        auto stats = analytics.Calculate(1, offers, {g_work, g_unknown_comp});
        EXPECT_EQ(stats.size(), static_cast<std::size_t>(2));

        EXPECT_EQ(stats[0].offer_count, static_cast<std::size_t>(1));
        EXPECT_TRUE(stats[0].median_kopecks.has_value());
        if (stats[0].median_kopecks) {
            EXPECT_NEAR(*stats[0].median_kopecks, 150000.0);
        }

        EXPECT_EQ(stats[1].offer_count, static_cast<std::size_t>(2));
        EXPECT_EQ(stats[1].company_count, static_cast<std::size_t>(2));
        EXPECT_TRUE(!stats[1].median_kopecks.has_value());
    }

    // 4. Неизвестный город или операция не получают рыночных квантилей
    void Test4_UnknownCityAndOperationExcludedFromQuantiles() {
        prices::Analytics analytics;
        auto g_city_unk = MakeGroup("unknown", "Замена помпы", "1 услуга", prices::PriceType::kExact);
        auto g_op_unk = MakeGroup("Москва", "unknown", "1 услуга", prices::PriceType::kExact);

        std::vector<prices::Offer> offers = {
            MakeOffer("s1", "1", "c1", g_city_unk, 200000),
            MakeOffer("s2", "1", "c2", g_op_unk, 300000),
        };

        auto stats = analytics.Calculate(1, offers, {g_city_unk, g_op_unk});
        EXPECT_EQ(stats.size(), static_cast<std::size_t>(2));
        EXPECT_EQ(stats[0].offer_count, static_cast<std::size_t>(1));
        EXPECT_TRUE(!stats[0].median_kopecks.has_value());
        EXPECT_EQ(stats[1].offer_count, static_cast<std::size_t>(1));
        EXPECT_TRUE(!stats[1].median_kopecks.has_value());
    }

    // 5. Диапазоны (kRange) считаются отдельно от точных цен (kExact) и нижних границ (kFrom)
    void Test5_RangesSeparateFromExactAndFrom() {
        prices::Analytics analytics;
        auto g_exact = MakeGroup("Москва", "Ремонт платы", "1 услуга", prices::PriceType::kExact);
        auto g_from = MakeGroup("Москва", "Ремонт платы", "1 услуга", prices::PriceType::kFrom);
        auto g_range = MakeGroup("Москва", "Ремонт платы", "1 услуга", prices::PriceType::kRange);

        std::vector<prices::Offer> offers = {
            MakeOffer("s1", "1", "c1", g_exact, 200000, 200000),
            MakeOffer("s2", "1", "c2", g_exact, 300000, 300000),
            MakeOffer("s3", "1", "c3", g_from, 150000, std::nullopt),
            MakeOffer("s4", "1", "c4", g_range, 100000, 500000),
            MakeOffer("s5", "1", "c5", g_range, 120000, 480000),
        };

        auto stats = analytics.Calculate(2, offers, {g_exact, g_from, g_range});
        EXPECT_EQ(stats.size(), static_cast<std::size_t>(3));

        // kExact
        EXPECT_EQ(stats[0].offer_count, static_cast<std::size_t>(2));
        EXPECT_TRUE(stats[0].median_kopecks.has_value());
        if (stats[0].median_kopecks) {
            EXPECT_NEAR(*stats[0].median_kopecks, 250000.0);
        }

        // kFrom
        EXPECT_EQ(stats[1].offer_count, static_cast<std::size_t>(1));
        EXPECT_TRUE(stats[1].median_kopecks.has_value());
        if (stats[1].median_kopecks) {
            EXPECT_NEAR(*stats[1].median_kopecks, 150000.0);
        }

        // kRange — отдельная строка со счётчиками, но без точечной медианы
        EXPECT_EQ(stats[2].group.price_type, prices::PriceType::kRange);
        EXPECT_EQ(stats[2].offer_count, static_cast<std::size_t>(2));
        EXPECT_EQ(stats[2].company_count, static_cast<std::size_t>(2));
        EXPECT_TRUE(!stats[2].p25_kopecks.has_value());
        EXPECT_TRUE(!stats[2].median_kopecks.has_value());
        EXPECT_TRUE(!stats[2].p75_kopecks.has_value());
    }

    // 6. Типы kNegotiated, kMissing и kConditionalZero
    void Test6_NegotiatedMissingAndConditionalZero() {
        prices::Analytics analytics;
        auto g_zero = MakeGroup("Москва", "Диагностика", "1 приём", prices::PriceType::kConditionalZero);
        auto g_neg = MakeGroup("Москва", "Диагностика", "1 приём", prices::PriceType::kNegotiated);
        auto g_miss = MakeGroup("Москва", "Диагностика", "1 приём", prices::PriceType::kMissing);

        std::vector<prices::Offer> offers = {
            MakeOffer("s1", "1", "c1", g_zero, 0),
            MakeOffer("s2", "1", "c2", g_neg, std::nullopt),
            MakeOffer("s3", "1", "c3", g_miss, std::nullopt),
        };

        auto stats = analytics.Calculate(3, offers, {g_zero, g_neg, g_miss});
        EXPECT_EQ(stats.size(), static_cast<std::size_t>(3));

        EXPECT_EQ(stats[0].offer_count, static_cast<std::size_t>(1));
        EXPECT_TRUE(stats[0].median_kopecks.has_value());
        if (stats[0].median_kopecks) {
            EXPECT_NEAR(*stats[0].median_kopecks, 0.0);
        }

        EXPECT_EQ(stats[1].offer_count, static_cast<std::size_t>(1));
        EXPECT_TRUE(!stats[1].median_kopecks.has_value());

        EXPECT_EQ(stats[2].offer_count, static_cast<std::size_t>(1));
        EXPECT_TRUE(!stats[2].median_kopecks.has_value());
    }

    // 7. Подсчёт независимых компаний (зеркала сети, дубли, регистр, пустой/unknown company_group)
    void Test7_IndependentCompaniesCount() {
        prices::Analytics analytics;
        auto g = MakeGroup("СПб", "Гигиена", "1 челюсть", prices::PriceType::kExact);

        std::vector<prices::Offer> offers = {
            // Два разных сайта одной сети (разный регистр и пробелы) -> 1 компания
            MakeOffer("mirror_1", "a", "NetClinic", g, 400000),
            MakeOffer("mirror_2", "b", " netclinic ", g, 420000),
            // Два предложения одного сайта одной компании -> всё ещё та же 1 компания
            MakeOffer("mirror_1", "c", "netclinic", g, 450000),
            // Другая независимая компания -> +1
            MakeOffer("site_3", "a", "OtherClinic", g, 500000),
            // Две записи с пустым / unknown company_group от РАЗНЫХ source_id -> +2 независимых источника
            MakeOffer("site_4", "a", "", g, 510000),
            MakeOffer("site_5", "a", "unknown", g, 520000),
            // Ещё одна запись от site_4 -> НЕ увеличивает счётчик
            MakeOffer("site_4", "b", "", g, 530000),
        };

        auto stats = analytics.Calculate(4, offers, {g});
        EXPECT_EQ(stats.size(), static_cast<std::size_t>(1));
        EXPECT_EQ(stats[0].offer_count, static_cast<std::size_t>(7));
        EXPECT_EQ(stats[0].company_count, static_cast<std::size_t>(4));
    }

    // 8. Пустой список групп, дубликаты в groups и группа без оставшихся предложений
    void Test8_EmptyDuplicateAndZeroOfferGroups() {
        prices::Analytics analytics;
        auto g1 = MakeGroup("СПб", "Чистка", "1 зуб", prices::PriceType::kExact);
        auto g_empty = MakeGroup("СПб", "Удалённая услуга", "1 зуб", prices::PriceType::kExact);

        EXPECT_TRUE(analytics.Calculate(1, {}, {}).empty());

        std::vector<prices::Offer> offers = {
            MakeOffer("s1", "1", "c1", g1, 100000),
        };

        auto stats = analytics.Calculate(5, offers, {g1, g1, g_empty});
        EXPECT_EQ(stats.size(), static_cast<std::size_t>(2));
        EXPECT_EQ(stats[0].snapshot_id, static_cast<prices::SnapshotId>(5));
        EXPECT_EQ(stats[0].offer_count, static_cast<std::size_t>(1));

        EXPECT_EQ(stats[1].offer_count, static_cast<std::size_t>(0));
        EXPECT_EQ(stats[1].company_count, static_cast<std::size_t>(0));
        EXPECT_TRUE(!stats[1].p25_kopecks.has_value());
        EXPECT_TRUE(!stats[1].median_kopecks.has_value());
        EXPECT_TRUE(!stats[1].p75_kopecks.has_value());
    }

    // 9. Частичный пересчёт игнорирует незапрошенные группы
    void Test9_PartialRecalculationOnlyRequestedGroups() {
        prices::Analytics analytics;
        auto g_target = MakeGroup("Москва", "Замена ТЭНа", "1 услуга", prices::PriceType::kExact);
        auto g_other = MakeGroup("Москва", "Замена ремня", "1 услуга", prices::PriceType::kExact);

        std::vector<prices::Offer> offers = {
            MakeOffer("s1", "1", "c1", g_target, 200000),
            MakeOffer("s2", "1", "c2", g_other, 999900),
        };

        auto stats = analytics.Calculate(6, offers, {g_target});
        EXPECT_EQ(stats.size(), static_cast<std::size_t>(1));
        EXPECT_EQ(stats[0].group.operation, std::string("Замена ТЭНа"));
        EXPECT_EQ(stats[0].offer_count, static_cast<std::size_t>(1));
        if (stats[0].median_kopecks) {
            EXPECT_NEAR(*stats[0].median_kopecks, 200000.0);
        }
    }

    // 10. Независимость результата от порядка входных предложений
    void Test10_OrderIndependence() {
        prices::Analytics analytics;
        auto g = MakeGroup("Москва", "Монтаж", "1 шт.", prices::PriceType::kExact);

        std::vector<prices::Offer> a = {
            MakeOffer("s1", "1", "c1", g, 10000),
            MakeOffer("s2", "1", "c2", g, 50000),
            MakeOffer("s3", "1", "c3", g, 30000),
            MakeOffer("s4", "1", "c4", g, 20000),
        };
        std::vector<prices::Offer> b = {a[2], a[3], a[0], a[1]};

        auto sa = analytics.Calculate(7, a, {g});
        auto sb = analytics.Calculate(7, b, {g});

        EXPECT_EQ(sa.size(), static_cast<std::size_t>(1));
        EXPECT_EQ(sb.size(), static_cast<std::size_t>(1));
        EXPECT_EQ(sa[0].offer_count, sb[0].offer_count);
        EXPECT_EQ(sa[0].company_count, sb[0].company_count);
        EXPECT_TRUE(sa[0].p25_kopecks.has_value() && sb[0].p25_kopecks.has_value());
        EXPECT_TRUE(sa[0].median_kopecks.has_value() && sb[0].median_kopecks.has_value());
        EXPECT_TRUE(sa[0].p75_kopecks.has_value() && sb[0].p75_kopecks.has_value());
        if (sa[0].median_kopecks && sb[0].median_kopecks) {
            EXPECT_NEAR(*sa[0].p25_kopecks, *sb[0].p25_kopecks);
            EXPECT_NEAR(*sa[0].median_kopecks, *sb[0].median_kopecks);
            EXPECT_NEAR(*sa[0].p75_kopecks, *sb[0].p75_kopecks);
        }
    }

}  // namespace

int main() {
    Test1_ExactQuantilesOddAndEven();
    Test2_UnknownUnitSeparatedFromComparable();
    Test3_UnknownCompositionSeparatedFromComparable();
    Test4_UnknownCityAndOperationExcludedFromQuantiles();
    Test5_RangesSeparateFromExactAndFrom();
    Test6_NegotiatedMissingAndConditionalZero();
    Test7_IndependentCompaniesCount();
    Test8_EmptyDuplicateAndZeroOfferGroups();
    Test9_PartialRecalculationOnlyRequestedGroups();
    Test10_OrderIndependence();

    if (g_failures > 0) {
        std::cerr << "Analytics tests failed: " << g_failures << "\n";
        return EXIT_FAILURE;
    }
    std::cout << "All 10 analytics tests passed successfully!\n";
    return EXIT_SUCCESS;
}