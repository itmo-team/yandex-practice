#include "modules/comparison/comparison.h"

#include <cstddef>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace prices {
    namespace {

        inline void hash_combine(std::size_t& seed, std::size_t value) {
            seed ^= value + static_cast<std::size_t>(0x9e3779b97f4a7c15ULL) + (seed << 6) + (seed >> 2);
        }

        struct OfferKeyEq {
                bool operator()(const OfferKey& a, const OfferKey& b) const {
                    return a.source_id == b.source_id && a.local_key == b.local_key;
                }
        };

        struct OfferKeyHash {
                std::size_t operator()(const OfferKey& k) const {
                    std::size_t h = std::hash<std::string>{}(k.source_id);
                    hash_combine(h, std::hash<std::string>{}(k.local_key));
                    return h;
                }
        };

        struct GroupKeyEq {
                bool operator()(const GroupKey& a, const GroupKey& b) const {
                    return a.city == b.city &&
                           a.operation == b.operation &&
                           a.unit == b.unit &&
                           a.price_type == b.price_type &&
                           a.composition == b.composition;
                }
        };

        struct GroupKeyHash {
                std::size_t operator()(const GroupKey& g) const {
                    std::size_t h = std::hash<std::string>{}(g.city);
                    hash_combine(h, std::hash<std::string>{}(g.operation));
                    hash_combine(h, std::hash<std::string>{}(g.unit));
                    hash_combine(h, std::hash<int>{}(static_cast<int>(g.price_type)));
                    hash_combine(h, std::hash<std::string>{}(g.composition));
                    return h;
                }
        };

        bool conditions_item_equal(const Condition& a, const Condition& b) {
            return a.status == b.status && a.amount_kopecks == b.amount_kopecks;
        }

        bool conditions_equal(const Conditions& a, const Conditions& b) {
            return conditions_item_equal(a.parts, b.parts) &&
                   conditions_item_equal(a.visit, b.visit) &&
                   conditions_item_equal(a.diagnostics, b.diagnostics) &&
                   conditions_item_equal(a.dismantling, b.dismantling) &&
                   conditions_item_equal(a.min_order, b.min_order) &&
                   conditions_item_equal(a.surcharge, b.surcharge);
        }

        bool offers_equal(const Offer& a, const Offer& b) {
            return a.company_group == b.company_group &&
                   GroupKeyEq{}(a.group, b.group) &&
                   a.lower_kopecks == b.lower_kopecks &&
                   a.upper_kopecks == b.upper_kopecks &&
                   conditions_equal(a.conditions, b.conditions);
        }

    }  // namespace

    SnapshotDiff Comparison::Compare(
        SnapshotId snapshot_id,
        std::optional<SnapshotId> previous_id,
        const std::vector<Offer>& previous_offers,
        const std::vector<Offer>& current_offers,
        const std::vector<PageResult>& pages) const {
        SnapshotDiff diff;
        diff.snapshot_id = snapshot_id;
        diff.previous_id = previous_id;
        diff.pages = pages;

        // Белый список: удаление учитываем ТОЛЬКО для сайтов со статусом kProcessed
        std::unordered_map<SourceId, PageStatus> final_status;
        final_status.reserve(pages.size());
        for (const auto& page : pages) {
            final_status[page.source_id] = page.status;
        }

        std::unordered_set<SourceId> processed_sources;
        for (const auto& [source_id, status] : final_status) {
            if (status == PageStatus::kProcessed) {
                processed_sources.insert(source_id);
            }
        }

        std::unordered_map<OfferKey, const Offer*, OfferKeyHash, OfferKeyEq> prev_map;
        prev_map.reserve(previous_offers.size());
        for (const auto& offer : previous_offers) {
            prev_map[offer.key] = &offer;
        }

        std::unordered_map<OfferKey, const Offer*, OfferKeyHash, OfferKeyEq> curr_map;
        curr_map.reserve(current_offers.size());
        for (const auto& offer : current_offers) {
            curr_map[offer.key] = &offer;
        }

        std::unordered_set<GroupKey, GroupKeyHash, GroupKeyEq> affected_set;
        auto add_affected_group = [&](const GroupKey& g) {
            if (affected_set.insert(g).second) {
                diff.affected_groups.push_back(g);
            }
        };

        std::unordered_set<OfferKey, OfferKeyHash, OfferKeyEq> seen_curr;
        seen_curr.reserve(current_offers.size());
        for (const auto& curr : current_offers) {
            if (!seen_curr.insert(curr.key).second) {
                continue;
            }
            auto it = prev_map.find(curr.key);
            if (it == prev_map.end()) {
                diff.added.push_back(curr.key);
                add_affected_group(curr.group);
            } else if (!offers_equal(*it->second, curr)) {
                diff.changed.push_back(curr.key);
                add_affected_group(it->second->group);
                add_affected_group(curr.group);
            }
        }

        std::unordered_set<OfferKey, OfferKeyHash, OfferKeyEq> seen_prev;
        seen_prev.reserve(previous_offers.size());
        for (const auto& prev : previous_offers) {
            if (!seen_prev.insert(prev.key).second) {
                continue;
            }
            if (curr_map.find(prev.key) != curr_map.end()) {
                continue;
            }
            // Если сайта нет в processed_sources (kUnavailable, kFailed или не участвовал в частичном обновлении) — не удаляем
            if (processed_sources.find(prev.key.source_id) == processed_sources.end()) {
                continue;
            }
            diff.removed.push_back(prev.key);
            add_affected_group(prev.group);
        }

        return diff;
    }

}  // namespace prices