#include <charconv>
#include <iostream>
#include <string>
#include <vector>

#include "modules/analytics/analytics.h"
#include "modules/benchmarks/benchmarks.h"

bool SameStats(const prices::GroupStats& a, const prices::GroupStats& b) {
    return a.snapshot_id == b.snapshot_id && a.group.city == b.group.city &&
           a.group.operation == b.group.operation && a.group.unit == b.group.unit &&
           a.group.price_type == b.group.price_type && a.group.composition == b.group.composition &&
           a.offer_count == b.offer_count && a.company_count == b.company_count &&
           a.p25_kopecks == b.p25_kopecks && a.median_kopecks == b.median_kopecks &&
           a.p75_kopecks == b.p75_kopecks;
}

bool ReadCount(const std::string& text, int& number) {
    const char* end = text.data() + text.size();
    auto parsed = std::from_chars(text.data(), end, number);
    return parsed.ec == std::errc{} && parsed.ptr == end && number > 0;
}

int main(int argc, char** argv) {
    if (argc != 4) {
        std::cerr << "Usage: analytics-benchmark <full|partial> <groups> <changed_groups>\n";
        return 1;
    }
    std::string mode = argv[1];
    int group_count = 0;
    int changed_count = 0;
    if ((mode != "full" && mode != "partial") || !ReadCount(argv[2], group_count) ||
        !ReadCount(argv[3], changed_count) || changed_count > group_count) {
        std::cerr << "Expected full or partial and 0 < changed_groups <= groups\n";
        return 1;
    }
    constexpr int offers_per_group = 50;
    std::vector<prices::GroupKey> groups;
    std::vector<prices::Offer> offers;
    for (int i = 0; i < group_count; ++i) {
        prices::GroupKey group{"Москва", "service_" + std::to_string(i), "шт", prices::PriceType::kExact, "work"};
        groups.push_back(group);
        for (int j = 0; j < offers_per_group; ++j) {
            prices::Offer offer{};
            offer.key.source_id = "source_" + std::to_string(j);
            offer.key.local_key = group.operation;
            offer.company_group = "company_" + std::to_string(j / 2);
            offer.group = group;
            offer.lower_kopecks = 100000 + 100LL * i + 500 * j;
            offers.push_back(offer);
        }
    }
    prices::Analytics analytics;
    auto stats = analytics.Calculate(1, offers, groups);
    std::vector<prices::GroupKey> changed(groups.begin(), groups.begin() + changed_count);
    for (int i = 0; i < changed_count; ++i) {
        prices::Offer& offer = offers[static_cast<std::size_t>(i) * offers_per_group];
        offer.lower_kopecks = 500000 + 100LL * i;
    }
    prices::Benchmarks timer;
    timer.Start();
    if (mode == "full") {
        stats = analytics.Calculate(2, offers, groups);
    } else {
        auto updated = analytics.Calculate(2, offers, changed);
        if (updated.size() != changed.size() || stats.size() != groups.size()) {
            std::cerr << "Unexpected group count\n";
            return 1;
        }
        for (auto& row : stats) {
            row.snapshot_id = 2;
        }
        for (std::size_t i = 0; i < updated.size(); ++i) {
            stats[i] = updated[i];
        }
    }
    auto result = timer.GetResult();
    auto reference = analytics.Calculate(2, offers, groups);
    if (stats.size() != groups.size() || reference.size() != groups.size()) {
        std::cerr << "Missing groups\n";
        return 1;
    }
    for (std::size_t i = 0; i < stats.size(); ++i) {
        if (!SameStats(stats[i], reference[i]) || stats[i].offer_count != offers_per_group ||
            stats[i].company_count != offers_per_group / 2 || !stats[i].median_kopecks.has_value()) {
            std::cerr << "Invalid statistics for group " << i << '\n';
            return 1;
        }
    }
    std::cout << "mode,groups,changed_groups,offers,seconds,peak_bytes\n";
    std::cout << mode << ',' << groups.size() << ',' << changed.size() << ',' << offers.size() << ',' << result.elapsed_seconds << ',';
    if (result.peak_memory_bytes.has_value()) {
        std::cout << result.peak_memory_bytes.value();
    }
    std::cout << '\n';
    return 0;
}
