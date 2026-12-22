#include "modules/parser/parser.h"

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "modules/parser/html_parser.h"
#include "modules/parser/raw_extractor.h"
#include "modules/parser/text_utils.h"

namespace prices {
namespace {

using parser_detail::HtmlLine;
using parser_detail::ParsedHtml;
using parser_detail::RawPriceMatch;

bool is_block_or_http_error(const ParsedHtml& parsed) {
    std::string head = parser_detail::normalize_for_match(parsed.meta.title + " " + parsed.meta.h1);
    if (parser_detail::contains_word(head, "404") ||
        head.find("страница не найдена") != std::string::npos ||
        head.find("page not found") != std::string::npos) {
        return true;
    }
    if (head.find("403 forbidden") != std::string::npos ||
        head.find("access denied") != std::string::npos ||
        head.find("доступ запрещен") != std::string::npos ||
        head.find("доступ ограничен") != std::string::npos) {
        return true;
    }
    if (head.find("just a moment") != std::string::npos ||
        head.find("cloudflare") != std::string::npos ||
        head.find("ddos-guard") != std::string::npos ||
        head.find("вы не робот") != std::string::npos) {
        return true;
    }
    return false;
}

void merge_split_prefix_lines(std::vector<HtmlLine>& lines) {
    for (size_t i = 0; i + 1 < lines.size(); ++i) {
        std::string norm = parser_detail::normalize_for_match(lines[i].text);
        if ((norm == "от" || norm == "до") && !lines[i + 1].text.empty() &&
            parser_detail::is_ascii_digit(lines[i + 1].text[0])) {
            lines[i + 1].text = lines[i].text + " " + lines[i + 1].text;
            lines[i].text.clear();
        }
    }
}

bool is_skip_title_candidate(const std::string& line_text) {
    std::string norm = parser_detail::normalize_for_match(line_text);
    if (norm.empty()) return true;

    static const char* kExactNoise[] = {
        "-", "—", "подробнее", "записаться", "запись на прием", "подробнее записаться",
        "узнать подробнее", "заказать", "выбрать", "стоимость", "цены", "прайс",
        "прайс-лист", "услуги", "наши цены", "другие услуги", "назад", "на главную"
    };
    for (const char* w : kExactNoise) {
        if (norm == w) return true;
    }

    if (norm.rfind("обновлено:", 0) == 0) return true;
    if (parser_detail::utf8_char_count(norm) <= 35 &&
        (norm.find(" мин") != std::string::npos || norm.find(" час") != std::string::npos ||
         norm.find(" прием") != std::string::npos)) {
        return true;
    }

    if (line_text.find('_') != std::string::npos || line_text.find('@') != std::string::npos) return true;
    if (!parser_detail::has_letters(line_text)) return true;

    if (!parser_detail::has_cyrillic(line_text) && parser_detail::utf8_char_count(line_text) <= 20) {
        for (char c : line_text) {
            if (parser_detail::is_ascii_digit(c)) return true;
        }
    }

    size_t len = parser_detail::utf8_char_count(line_text);
    if (len > 110) return true;
    if (len > 35 && (line_text.back() == '.' || line_text.back() == '!' || line_text.back() == '?')) {
        return true;
    }

    return false;
}

std::string find_service_title_backward(const std::vector<HtmlLine>& lines,
                                        const std::vector<RawPriceMatch>& matches,
                                        size_t cur_idx,
                                        const std::string& fallback_h1) {
    size_t min_idx = (cur_idx > 12) ? cur_idx - 12 : 0;
    for (size_t k = cur_idx; k > min_idx;) {
        --k;
        if (matches[k].found) break;
        if (is_skip_title_candidate(lines[k].text)) continue;
        return lines[k].text;
    }
    return fallback_h1;
}

}  // namespace

std::optional<std::vector<RawOffer>> Parser::Parse(
    std::string_view html,
    const Source& source,
    PageSnapshotId page_snapshot_id) const {
    if (html.empty()) {
        return std::nullopt;
    }

    std::string utf8_html = parser_detail::ensure_utf8(html);
    ParsedHtml parsed = parser_detail::parse_html_document(utf8_html, source.url);

    if (parsed.lines.empty() || is_block_or_http_error(parsed)) {
        return std::nullopt;
    }

    merge_split_prefix_lines(parsed.lines);

    std::vector<RawPriceMatch> matches(parsed.lines.size());
    for (size_t i = 0; i < parsed.lines.size(); ++i) {
        matches[i] = parser_detail::extract_raw_price_from_line(parsed.lines[i]);
    }

    std::vector<RawOffer> offers;
    std::unordered_set<std::string> dedup_page_offers;
    std::unordered_map<std::string, int> local_key_counts;

    for (size_t i = 0; i < parsed.lines.size(); ++i) {
        const auto& pm = matches[i];
        if (!pm.found) continue;

        std::string raw_op = pm.inline_service;
        if (raw_op.empty()) {
            raw_op = find_service_title_backward(parsed.lines, matches, i, parsed.meta.h1);
        }
        if (raw_op.empty()) raw_op = parsed.meta.title;
        if (raw_op.empty()) continue;

        std::string norm_op = parser_detail::normalize_for_match(raw_op);
        std::string dedup_key = norm_op + "|" + pm.raw_price;
        if (!dedup_page_offers.insert(dedup_key).second) continue;

        std::string raw_unit = pm.raw_unit.empty()
            ? parser_detail::extract_explicit_raw_unit(raw_op)
            : pm.raw_unit;
        std::string raw_cond = pm.raw_conditions.empty()
            ? parser_detail::extract_explicit_raw_conditions(raw_op)
            : pm.raw_conditions;

        // Стабильный local_key без цены, чтобы Comparison видел изменение цены между снимками
        std::string base_key = raw_unit.empty()
            ? norm_op
            : (norm_op + "|" + parser_detail::normalize_for_match(raw_unit));
        int& cnt = local_key_counts[base_key];
        ++cnt;
        std::string local_key = (cnt == 1) ? base_key : (base_key + "#" + std::to_string(cnt));

        RawOffer offer;
        offer.page_snapshot_id = page_snapshot_id;
        offer.local_key = std::move(local_key);
        offer.operation = std::move(raw_op);
        offer.price = pm.raw_price;
        offer.unit = std::move(raw_unit);
        offer.conditions = std::move(raw_cond);
        offers.push_back(std::move(offer));
    }

    if (offers.empty()) {
        return std::nullopt;
    }

    return offers;
}

}  // namespace prices