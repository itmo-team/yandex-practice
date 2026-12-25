#include "modules/comparison/comparison.h"

#include <cstdlib>
#include <iostream>
#include <optional>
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

#define EXPECT_TRUE(x) Check((x), #x, __LINE__)
#define EXPECT_EQ(a, b) Check((a) == (b), #a " == " #b, __LINE__)

    bool SameOfferKey(const prices::OfferKey& a, const prices::OfferKey& b) {
        return a.source_id == b.source_id && a.local_key == b.local_key;
    }

    bool SameGroupKey(const prices::GroupKey& a, const prices::GroupKey& b) {
        return a.city == b.city &&
               a.operation == b.operation &&
               a.unit == b.unit &&
               a.price_type == b.price_type &&
               a.composition == b.composition;
    }

    bool ContainsKey(const std::vector<prices::OfferKey>& list, const prices::OfferKey& target) {
        for (const auto& k : list) {
            if (SameOfferKey(k, target)) {
                return true;
            }
        }
        return false;
    }

    bool ContainsGroup(const std::vector<prices::GroupKey>& list, const prices::GroupKey& target) {
        for (const auto& g : list) {
            if (SameGroupKey(g, target)) {
                return true;
            }
        }
        return false;
    }

    prices::Offer MakeOffer(const std::string& source_id, const std::string& local_key, prices::RawOfferId raw_id, const std::string& operation, prices::PriceType price_type, std::optional<prices::Kopecks> lower, std::optional<prices::Kopecks> upper = std::nullopt) {
        prices::Offer o;
        o.key = prices::OfferKey{source_id, local_key};
        o.raw_offer_id = raw_id;
        o.company_group = "company_" + source_id;
        o.group = prices::GroupKey{"Москва", operation, "1 шт.", price_type, "работа"};
        o.lower_kopecks = lower;
        o.upper_kopecks = upper;
        return o;
    }

    // 1. Новые предложения (в том числе самый первый снимок без previous_id)
    void TestAddedOffers() {
        prices::Comparison cmp;
        auto o1 = MakeOffer("site_a", "op1", 1, "Замена ТЭНа", prices::PriceType::kExact, 150000);
        auto o2 = MakeOffer("site_a", "op2", 2, "Замена помпы", prices::PriceType::kFrom, 120000);

        std::vector<prices::PageResult> pages = {
            {"site_a", prices::PageStatus::kProcessed},
        };

        auto diff = cmp.Compare(1, std::nullopt, {}, {o1, o2}, pages);
        EXPECT_EQ(diff.snapshot_id, static_cast<prices::SnapshotId>(1));
        EXPECT_TRUE(!diff.previous_id.has_value());
        EXPECT_EQ(diff.added.size(), static_cast<size_t>(2));
        EXPECT_EQ(diff.changed.size(), static_cast<size_t>(0));
        EXPECT_EQ(diff.removed.size(), static_cast<size_t>(0));
        EXPECT_EQ(diff.affected_groups.size(), static_cast<size_t>(2));
        EXPECT_TRUE(ContainsKey(diff.added, o1.key));
        EXPECT_TRUE(ContainsKey(diff.added, o2.key));
        EXPECT_TRUE(ContainsGroup(diff.affected_groups, o1.group));
        EXPECT_TRUE(ContainsGroup(diff.affected_groups, o2.group));
    }

    // 2. Изменённые предложения: цена, условия, смена группы (обе группы в affected_groups), игнор raw_offer_id
    void TestChangedOffers() {
        prices::Comparison cmp;

        auto prev_same = MakeOffer("site_a", "same", 1, "Чистка", prices::PriceType::kExact, 100000);
        auto curr_same = MakeOffer("site_a", "same", 999, "Чистка", prices::PriceType::kExact, 100000);

        auto prev_price = MakeOffer("site_a", "price_chg", 2, "Замена ТЭНа", prices::PriceType::kExact, 150000);
        auto curr_price = MakeOffer("site_a", "price_chg", 1000, "Замена ТЭНа", prices::PriceType::kExact, 180000);

        auto prev_cond = MakeOffer("site_a", "cond_chg", 3, "Диагностика", prices::PriceType::kExact, 50000);
        auto curr_cond = MakeOffer("site_a", "cond_chg", 1001, "Диагностика", prices::PriceType::kExact, 50000);
        curr_cond.conditions.parts.status = prices::ConditionStatus::kPaidSeparately;

        auto prev_grp = MakeOffer("site_a", "grp_chg", 4, "Монтаж", prices::PriceType::kFrom, 200000);
        auto curr_grp = MakeOffer("site_a", "grp_chg", 1002, "Монтаж", prices::PriceType::kExact, 200000);

        std::vector<prices::PageResult> pages = {
            {"site_a", prices::PageStatus::kProcessed},
        };

        auto diff = cmp.Compare(
            2, 1,
            {prev_same, prev_price, prev_cond, prev_grp},
            {curr_same, curr_price, curr_cond, curr_grp},
            pages);

        EXPECT_EQ(diff.added.size(), static_cast<size_t>(0));
        EXPECT_EQ(diff.removed.size(), static_cast<size_t>(0));
        EXPECT_EQ(diff.changed.size(), static_cast<size_t>(3));
        EXPECT_TRUE(!ContainsKey(diff.changed, prev_same.key));
        EXPECT_TRUE(ContainsKey(diff.changed, prev_price.key));
        EXPECT_TRUE(ContainsKey(diff.changed, prev_cond.key));
        EXPECT_TRUE(ContainsKey(diff.changed, prev_grp.key));

        // Для grp_chg должны попасть и старая (kFrom), и новая (kExact) группы
        EXPECT_TRUE(ContainsGroup(diff.affected_groups, prev_grp.group));
        EXPECT_TRUE(ContainsGroup(diff.affected_groups, curr_grp.group));
        EXPECT_TRUE(ContainsGroup(diff.affected_groups, prev_price.group));
        EXPECT_TRUE(ContainsGroup(diff.affected_groups, prev_cond.group));
        EXPECT_TRUE(!ContainsGroup(diff.affected_groups, prev_same.group));
    }

    // 3. Удалённые предложения на успешно обработанном сайте
    void TestRemovedOffersOnProcessedSource() {
        prices::Comparison cmp;
        auto prev1 = MakeOffer("site_a", "op1", 1, "Замена ТЭНа", prices::PriceType::kExact, 150000);
        auto prev2 = MakeOffer("site_a", "op2", 2, "Замена помпы", prices::PriceType::kExact, 120000);

        std::vector<prices::PageResult> pages = {
            {"site_a", prices::PageStatus::kProcessed},
        };

        auto diff = cmp.Compare(2, 1, {prev1, prev2}, {prev1}, pages);
        EXPECT_EQ(diff.added.size(), static_cast<size_t>(0));
        EXPECT_EQ(diff.changed.size(), static_cast<size_t>(0));
        EXPECT_EQ(diff.removed.size(), static_cast<size_t>(1));
        EXPECT_TRUE(ContainsKey(diff.removed, prev2.key));
        EXPECT_EQ(diff.affected_groups.size(), static_cast<size_t>(1));
        EXPECT_TRUE(ContainsGroup(diff.affected_groups, prev2.group));
    }

    // 4. Недоступные и упавшие сайты не дают ложных удалений
    void TestUnavailableAndFailedSourcesNotRemoved() {
        prices::Comparison cmp;
        auto prev_unavail = MakeOffer("site_unavail", "op1", 1, "Замена ТЭНа", prices::PriceType::kExact, 150000);
        auto prev_failed = MakeOffer("site_fail", "op2", 2, "Замена помпы", prices::PriceType::kExact, 120000);

        std::vector<prices::PageResult> pages = {
            {"site_unavail", prices::PageStatus::kUnavailable},
            {"site_fail", prices::PageStatus::kFailed},
        };

        auto diff = cmp.Compare(2, 1, {prev_unavail, prev_failed}, {}, pages);
        EXPECT_EQ(diff.added.size(), static_cast<size_t>(0));
        EXPECT_EQ(diff.changed.size(), static_cast<size_t>(0));
        EXPECT_EQ(diff.removed.size(), static_cast<size_t>(0));
        EXPECT_EQ(diff.affected_groups.size(), static_cast<size_t>(0));
    }

    // 5. Частичное обновление: обновлён только site_a, а site_b отсутствует в pages
    void TestPartialUpdateOtherSourcesNotRemoved() {
        prices::Comparison cmp;
        auto a_keep = MakeOffer("site_a", "keep", 1, "Замена ТЭНа", prices::PriceType::kExact, 150000);
        auto a_del = MakeOffer("site_a", "del", 2, "Чистка фильтра", prices::PriceType::kExact, 90000);
        auto b_untouched = MakeOffer("site_b", "op_b", 3, "Замена помпы", prices::PriceType::kExact, 200000);

        // В частичном обновлении передали только site_a со статусом kProcessed
        std::vector<prices::PageResult> pages = {
            {"site_a", prices::PageStatus::kProcessed},
        };

        auto diff = cmp.Compare(2, 1, {a_keep, a_del, b_untouched}, {a_keep}, pages);
        EXPECT_EQ(diff.added.size(), static_cast<size_t>(0));
        EXPECT_EQ(diff.changed.size(), static_cast<size_t>(0));
        EXPECT_EQ(diff.removed.size(), static_cast<size_t>(1));
        EXPECT_TRUE(ContainsKey(diff.removed, a_del.key));
        EXPECT_TRUE(!ContainsKey(diff.removed, b_untouched.key));
        EXPECT_EQ(diff.affected_groups.size(), static_cast<size_t>(1));
        EXPECT_TRUE(ContainsGroup(diff.affected_groups, a_del.group));
        EXPECT_TRUE(!ContainsGroup(diff.affected_groups, b_untouched.group));
    }

    // 6. Если список pages пуст — удаления не фиксируются
    void TestEmptyPagesNoRemovals() {
        prices::Comparison cmp;
        auto prev = MakeOffer("site_a", "op1", 1, "Замена ТЭНа", prices::PriceType::kExact, 150000);

        auto diff = cmp.Compare(2, 1, {prev}, {}, {});
        EXPECT_EQ(diff.removed.size(), static_cast<size_t>(0));
        EXPECT_EQ(diff.affected_groups.size(), static_cast<size_t>(0));
    }

}  // namespace

int main() {
    TestAddedOffers();
    TestChangedOffers();
    TestRemovedOffersOnProcessedSource();
    TestUnavailableAndFailedSourcesNotRemoved();
    TestPartialUpdateOtherSourcesNotRemoved();
    TestEmptyPagesNoRemovals();

    if (g_failures > 0) {
        std::cerr << "Comparison tests failed: " << g_failures << "\n";
        return EXIT_FAILURE;
    }
    std::cout << "All 6 comparison tests passed successfully!\n";
    return EXIT_SUCCESS;
}