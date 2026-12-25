#include "modules/analytics/analytics.h"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace prices {
    namespace {

        inline void hash_combine(std::size_t& seed, std::size_t value) {
            seed ^= value + static_cast<std::size_t>(0x9e3779b97f4a7c15ULL) + (seed << 6) + (seed >> 2);
        }

        std::string trim_and_ascii_lower(const std::string& s) {
            std::size_t l = 0;
            while (l < s.size() && (s[l] == ' ' || s[l] == '\t' || s[l] == '\r' || s[l] == '\n')) {
                ++l;
            }
            std::size_t r = s.size();
            while (r > l &&
                   (s[r - 1] == ' ' || s[r - 1] == '\t' || s[r - 1] == '\r' || s[r - 1] == '\n')) {
                --r;
            }
            std::string out = s.substr(l, r - l);
            for (char& c : out) {
                if (c >= 'A' && c <= 'Z') {
                    c = static_cast<char>(c - 'A' + 'a');
                }
            }
            return out;
        }

        bool is_unknown_token(const std::string& s) {
            std::string norm = trim_and_ascii_lower(s);
            return norm.empty() || norm == "unknown";
        }

        std::string normalize_group_field(const std::string& s) {
            if (is_unknown_token(s)) {
                return "unknown";
            }
            return s;
        }

        bool is_unknown_group(const GroupKey& g) {
            return is_unknown_token(g.city) ||
                   is_unknown_token(g.operation) ||
                   is_unknown_token(g.unit) ||
                   is_unknown_token(g.composition);
        }

        struct GroupKeyEq {
                bool operator()(const GroupKey& a, const GroupKey& b) const {
                    return normalize_group_field(a.city) == normalize_group_field(b.city) &&
                           normalize_group_field(a.operation) == normalize_group_field(b.operation) &&
                           normalize_group_field(a.unit) == normalize_group_field(b.unit) &&
                           a.price_type == b.price_type &&
                           normalize_group_field(a.composition) == normalize_group_field(b.composition);
                }
        };

        struct GroupKeyHash {
                std::size_t operator()(const GroupKey& g) const {
                    std::size_t h = std::hash<std::string>{}(normalize_group_field(g.city));
                    hash_combine(h, std::hash<std::string>{}(normalize_group_field(g.operation)));
                    hash_combine(h, std::hash<std::string>{}(normalize_group_field(g.unit)));
                    hash_combine(h, std::hash<int>{}(static_cast<int>(g.price_type)));
                    hash_combine(h, std::hash<std::string>{}(normalize_group_field(g.composition)));
                    return h;
                }
        };

        struct GroupBucket {
                std::size_t offer_count = 0;
                std::unordered_set<std::string> companies;
                std::vector<double> values_kopecks;
        };

        std::optional<double> extract_numeric_kopecks(const Offer& offer) {
            switch (offer.group.price_type) {
                case PriceType::kExact:
                    if (offer.lower_kopecks.has_value()) {
                        return static_cast<double>(*offer.lower_kopecks);
                    }
                    if (offer.upper_kopecks.has_value()) {
                        return static_cast<double>(*offer.upper_kopecks);
                    }
                    return std::nullopt;

                case PriceType::kFrom:
                    if (offer.lower_kopecks.has_value()) {
                        return static_cast<double>(*offer.lower_kopecks);
                    }
                    return std::nullopt;

                case PriceType::kConditionalZero:
                    return static_cast<double>(offer.lower_kopecks.value_or(0));

                // Диапазоны, договорные и отсутствующие цены учитываются в offer_count/company_count,
                // но не смешиваются с точечными квантилями (median / p25 / p75).
                case PriceType::kRange:
                case PriceType::kNegotiated:
                case PriceType::kMissing:
                    return std::nullopt;
            }
            return std::nullopt;
        }

        double quantile_sorted(const std::vector<double>& sorted, double q) {
            if (sorted.size() == 1) {
                return sorted[0];
            }
            double pos = q * static_cast<double>(sorted.size() - 1);
            std::size_t lo = static_cast<std::size_t>(pos);
            std::size_t hi = (lo + 1 < sorted.size()) ? (lo + 1) : lo;
            double frac = pos - static_cast<double>(lo);
            return sorted[lo] + frac * (sorted[hi] - sorted[lo]);
        }

        std::string resolve_company_identity(const Offer& offer) {
            std::string norm_group = trim_and_ascii_lower(offer.company_group);
            if (!norm_group.empty() && norm_group != "unknown") {
                return "company:" + norm_group;
            }
            std::string norm_source = trim_and_ascii_lower(offer.key.source_id);
            if (!norm_source.empty()) {
                return "source:" + norm_source;
            }
            return "";
        }

    }  // namespace

    std::vector<GroupStats> Analytics::Calculate(
        SnapshotId snapshot_id,
        const std::vector<Offer>& offers,
        const std::vector<GroupKey>& groups) const {
        std::vector<GroupStats> result;
        if (groups.empty()) {
            return result;
        }

        std::unordered_map<GroupKey, std::size_t, GroupKeyHash, GroupKeyEq> group_index;
        group_index.reserve(groups.size());

        std::vector<GroupKey> unique_groups;
        unique_groups.reserve(groups.size());

        for (const auto& g : groups) {
            GroupKey normalized = g;
            normalized.city = normalize_group_field(g.city);
            normalized.operation = normalize_group_field(g.operation);
            normalized.unit = normalize_group_field(g.unit);
            normalized.composition = normalize_group_field(g.composition);
            if (group_index.find(normalized) == group_index.end()) {
                group_index[normalized] = unique_groups.size();
                unique_groups.push_back(std::move(normalized));
            }
        }

        std::vector<GroupBucket> buckets(unique_groups.size());

        for (const auto& offer : offers) {
            auto it = group_index.find(offer.group);
            if (it == group_index.end()) {
                continue;
            }
            GroupBucket& bucket = buckets[it->second];
            ++bucket.offer_count;

            std::string company_id = resolve_company_identity(offer);
            if (!company_id.empty()) {
                bucket.companies.insert(std::move(company_id));
            }

            // Для несопоставимых групп с unknown считаем только счётчики, без общих квантилей
            if (is_unknown_group(unique_groups[it->second])) {
                continue;
            }

            auto val = extract_numeric_kopecks(offer);
            if (val.has_value()) {
                bucket.values_kopecks.push_back(*val);
            }
        }

        result.reserve(unique_groups.size());
        for (std::size_t i = 0; i < unique_groups.size(); ++i) {
            GroupStats stats;
            stats.snapshot_id = snapshot_id;
            stats.group = unique_groups[i];
            stats.offer_count = buckets[i].offer_count;
            stats.company_count = buckets[i].companies.size();

            auto& vals = buckets[i].values_kopecks;
            if (!vals.empty()) {
                std::sort(vals.begin(), vals.end());
                stats.p25_kopecks = quantile_sorted(vals, 0.25);
                stats.median_kopecks = quantile_sorted(vals, 0.50);
                stats.p75_kopecks = quantile_sorted(vals, 0.75);
            }

            result.push_back(std::move(stats));
        }

        return result;
    }

}  // namespace prices