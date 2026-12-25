#include <charconv>
#include <iostream>
#include <string>
#include <unordered_map>
#include <vector>

#include "modules/analytics/analytics.h"
#include "modules/benchmarks/benchmarks.h"
#include "modules/comparison/comparison.h"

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
    return parsed.ec == std::errc{} && parsed.ptr == end && number >= 0;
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
        !ReadCount(argv[3], changed_count) || group_count == 0 || changed_count > group_count) {
        std::cerr << "Expected full or partial and 0 <= changed_groups <= groups\n";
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
    prices::Comparison comparison;
    auto stats = analytics.Calculate(1, offers, groups);
    std::vector<prices::PageResult> pages;
    for (int j = 0; j < offers_per_group; ++j) {
        pages.push_back({offers[j].key.source_id, prices::PageStatus::kProcessed});
    }
    auto current = offers;
    std::size_t added_count = 0;
    std::size_t removed_count = 0;
    for (int i = 0; i < changed_count; ++i) {
        std::size_t index = static_cast<std::size_t>(group_count - 1 - i) * offers_per_group;
        if (i % 4 == 0) {
            current[index].lower_kopecks = 500000 + 100LL * i;
        } else if (i % 4 == 1) {
            current.erase(current.begin() + index);
            ++removed_count;
        } else if (i % 4 == 2) {
            prices::Offer added = current[index];
            added.key.local_key += "_extra";
            current.push_back(added);
            ++added_count;
        } else {
            current[index].group = groups.back();
        }
    }
    prices::Benchmarks timer;
    prices::SnapshotDiff diff;
    timer.Start();
    if (mode == "full") {
        stats = analytics.Calculate(2, current, groups);
    } else {
        diff = comparison.Compare(2, 1, offers, current, pages);
        auto updated = analytics.Calculate(2, current, diff.affected_groups);
        std::unordered_map<std::string, std::size_t> positions;
        for (std::size_t i = 0; i < stats.size(); ++i) {
            stats[i].snapshot_id = 2;
            positions.emplace(stats[i].group.operation, i);
        }
        for (const auto& row : updated) {
            stats[positions.at(row.group.operation)] = row;
        }
    }
    auto result = timer.GetResult();
    if (mode == "full") {
        diff = comparison.Compare(2, 1, offers, current, pages);
    }
    std::size_t expected = static_cast<std::size_t>(changed_count);
    if (diff.added.size() != added_count || diff.removed.size() != removed_count ||
        diff.changed.size() != expected - added_count - removed_count ||
        diff.affected_groups.size() != expected) {
        std::cerr << "Unexpected snapshot differences\n";
        return 1;
    }
    auto reference = analytics.Calculate(2, current, groups);
    if (stats.size() != groups.size() || reference.size() != groups.size()) {
        std::cerr << "Missing groups\n";
        return 1;
    }
    for (std::size_t i = 0; i < stats.size(); ++i) {
        if (!SameStats(stats[i], reference[i])) {
            std::cerr << "Invalid statistics for group " << i << '\n';
            return 1;
        }
    }
    std::cout << "mode,groups,changed_groups,offers,seconds,peak_bytes\n";
    std::cout << mode << ',' << groups.size() << ',' << diff.affected_groups.size() << ',' << current.size() << ',' << result.elapsed_seconds << ',';
    if (result.peak_memory_bytes.has_value()) {
        std::cout << result.peak_memory_bytes.value();
    }
    std::cout << '\n';
    return 0;
}
