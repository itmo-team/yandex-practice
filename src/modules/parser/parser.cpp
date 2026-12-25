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
                if (lines[i].is_table_row || lines[i + 1].is_table_row) {
                    continue;
                }
                std::string norm = parser_detail::normalize_for_match(lines[i].text);
                if ((norm == "от" || norm == "до") && !lines[i + 1].text.empty() &&
                    parser_detail::is_ascii_digit(lines[i + 1].text[0])) {
                    lines[i + 1].text = lines[i].text + " " + lines[i + 1].text;
                    lines[i].text.clear();
                }
            }
        }

        bool is_duration_only_line(const std::string& norm) {
            size_t len = parser_detail::utf8_char_count(norm);
            if (len > 45) {
                return false;
            }
            if (norm.rfind("длительность", 0) == 0 || norm.rfind("время ", 0) == 0) {
                return true;
            }
            bool starts_quant = parser_detail::is_ascii_digit(norm[0]) ||
                                norm.rfind("от ", 0) == 0 ||
                                norm.rfind("до ", 0) == 0 ||
                                norm.rfind("около ", 0) == 0;
            if (!starts_quant) {
                return false;
            }
            return parser_detail::contains_word(norm, "мин") ||
                   norm.find("минут") != std::string::npos ||
                   norm.find("час") != std::string::npos ||
                   norm.find("прием") != std::string::npos;
        }

        bool is_tech_image_id(const std::string& s) {
            if (s.find('_') != std::string::npos || s.find('@') != std::string::npos) {
                return true;
            }
            if (parser_detail::has_cyrillic(s) || s.find(' ') != std::string::npos) {
                return false;
            }
            if (s.find('-') == std::string::npos && s.size() >= 6) {
                bool has_alpha = false;
                int digits = 0;
                for (char c : s) {
                    if (parser_detail::is_ascii_alpha(c)) {
                        has_alpha = true;
                    } else if (parser_detail::is_ascii_digit(c)) {
                        ++digits;
                    }
                }
                if (has_alpha && digits >= 3) {
                    return true;
                }
            }
            return false;
        }

        bool is_skip_title_candidate(const HtmlLine& line) {
            const std::string& line_text = line.text;
            std::string norm = parser_detail::normalize_for_match(line_text);
            if (norm.empty()) {
                return true;
            }

            static const char* kExactNoise[] = {
                "-", "—", "подробнее", "записаться", "запись на прием", "подробнее записаться",
                "узнать подробнее", "заказать", "выбрать", "стоимость", "цены", "прайс",
                "прайс-лист", "услуги", "наши цены", "другие услуги", "назад", "на главную",
                "вызвать мастера", "заказать звонок", "оставить заявку", "обратный звонок",
                "вызов мастера"};
            for (const char* w : kExactNoise) {
                if (norm == w) {
                    return true;
                }
            }

            if (norm.rfind("обновлено:", 0) == 0) {
                return true;
            }
            if (is_duration_only_line(norm)) {
                return true;
            }
            if (is_tech_image_id(line_text)) {
                return true;
            }
            if (!parser_detail::has_letters(line_text)) {
                return true;
            }
            if (line.is_heading) {
                return false;
            }

            size_t len = parser_detail::utf8_char_count(line_text);
            if (len > 140) {
                return true;
            }
            if (len > 60 && (line_text.back() == '.' || line_text.back() == '!' || line_text.back() == '?')) {
                return true;
            }

            return false;
        }

        std::string find_service_title_backward(const std::vector<HtmlLine>& lines, const std::vector<std::vector<RawPriceMatch>>& line_matches, size_t cur_idx, const std::string& fallback_h1) {
            size_t min_idx = (cur_idx > 18) ? cur_idx - 18 : 0;
            for (size_t k = cur_idx; k > min_idx;) {
                --k;
                if (!line_matches[k].empty()) {
                    break;
                }
                if (is_skip_title_candidate(lines[k])) {
                    continue;
                }
                return lines[k].text;
            }
            return fallback_h1;
        }

        std::string try_service_from_trailing(const std::string& trailing) {
            std::string cleaned = parser_detail::detail::clean_service_fragment(trailing);
            if (cleaned.empty() || !parser_detail::has_letters(cleaned)) {
                return "";
            }
            std::string unit = parser_detail::extract_explicit_raw_unit(cleaned);
            if (!unit.empty() && parser_detail::utf8_char_count(cleaned) <= 18) {
                return "";
            }
            HtmlLine tmp;
            tmp.text = cleaned;
            if (is_skip_title_candidate(tmp)) {
                return "";
            }
            return cleaned;
        }

        bool is_generic_service_word(const std::string& op) {
            std::string n = parser_detail::normalize_for_match(op);
            return n == "ремонт" || n == "услуга" || n == "услуги" || n == "работы" || n == "работа" || n == "монтаж";
        }

        bool is_footnote_line(const std::string& text) {
            std::string s = parser_detail::trim(text);
            if (s.empty()) {
                return false;
            }
            if (s[0] == '*') {
                return true;
            }
            std::string norm = parser_detail::normalize_for_match(s);
            if (norm.rfind("при отказе", 0) == 0 ||
                norm.rfind("в случае отказа", 0) == 0 ||
                norm.rfind("сноска", 0) == 0 ||
                norm.rfind("примечание", 0) == 0) {
                return true;
            }
            return false;
        }

        bool is_standalone_condition_note(const std::string& text) {
            std::string norm = parser_detail::normalize_for_match(text);
            if (norm.empty() || parser_detail::utf8_char_count(norm) > 100) {
                return false;
            }
            return norm.rfind("запчаст", 0) == 0 || norm.rfind("детал", 0) == 0 ||
                   norm.rfind("материал", 0) == 0 || norm.rfind("выезд", 0) == 0 ||
                   norm.rfind("диагностик", 0) == 0 || norm.rfind("демонтаж", 0) == 0 ||
                   norm.rfind("при ", 0) == 0 || norm.rfind("услов", 0) == 0 ||
                   norm.rfind("*", 0) == 0 ||
                   norm.find("оплачивается отдельно") != std::string::npos ||
                   norm.find("оплачиваются отдельно") != std::string::npos;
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

        std::vector<std::vector<RawPriceMatch>> line_matches(parsed.lines.size());
        for (size_t i = 0; i < parsed.lines.size(); ++i) {
            line_matches[i] = parser_detail::extract_raw_prices_from_line(parsed.lines[i]);
        }

        std::string page_footnote_cond;
        for (size_t i = parsed.lines.size(); i > 0; --i) {
            const auto& line = parsed.lines[i - 1];
            if (is_footnote_line(line.text)) {
                std::string cond = parser_detail::extract_explicit_raw_conditions(line.text);
                if (!cond.empty()) {
                    page_footnote_cond = cond;
                    break;
                }
            }
        }

        std::vector<RawOffer> offers;
        std::unordered_set<std::string> dedup_page_offers;
        std::unordered_map<std::string, int> local_key_counts;

        for (size_t i = 0; i < parsed.lines.size(); ++i) {
            const auto& matches = line_matches[i];
            if (matches.empty()) {
                continue;
            }

            if (is_footnote_line(parsed.lines[i].text) && !page_footnote_cond.empty()) {
                continue;
            }

            for (const auto& pm : matches) {
                if (!pm.found) {
                    continue;
                }

                std::string raw_op = pm.inline_service;
                if (raw_op.empty() || is_generic_service_word(raw_op)) {
                    std::string backward_title = find_service_title_backward(parsed.lines, line_matches, i, "");
                    if (!backward_title.empty()) {
                        raw_op = backward_title;
                    }
                }
                if (raw_op.empty()) {
                    raw_op = try_service_from_trailing(pm.trailing_context);
                }
                if (raw_op.empty()) {
                    raw_op = parsed.meta.h1;
                }
                if (raw_op.empty()) {
                    raw_op = parsed.meta.title;
                }
                if (raw_op.empty()) {
                    continue;
                }

                std::string raw_unit = pm.raw_unit.empty()
                                           ? parser_detail::extract_explicit_raw_unit(raw_op)
                                           : pm.raw_unit;
                std::string raw_cond = pm.raw_conditions.empty()
                                           ? parser_detail::extract_explicit_raw_conditions(raw_op)
                                           : pm.raw_conditions;

                if (raw_cond.empty() && !parsed.lines[i].is_table_row &&
                    i + 1 < parsed.lines.size() && line_matches[i + 1].empty() &&
                    !parsed.lines[i + 1].is_heading &&
                    is_standalone_condition_note(parsed.lines[i + 1].text)) {
                    raw_cond = parser_detail::extract_explicit_raw_conditions(parsed.lines[i + 1].text);
                }

                if (!page_footnote_cond.empty() &&
                    (parsed.lines[i].text.find('*') != std::string::npos ||
                     raw_op.find('*') != std::string::npos ||
                     pm.raw_price.find("бесплатно") != std::string::npos)) {
                    if (raw_cond.find(page_footnote_cond) == std::string::npos) {
                        raw_cond = raw_cond.empty()
                                       ? page_footnote_cond
                                       : (raw_cond + "; " + page_footnote_cond);
                    }
                }

                std::string norm_op = parser_detail::normalize_for_match(raw_op);
                std::string norm_unit = parser_detail::normalize_for_match(raw_unit);
                std::string norm_cond = parser_detail::normalize_for_match(raw_cond);

                std::string dedup_key = norm_op + "|" + pm.raw_price + "|" + norm_unit + "|" + norm_cond;
                if (!dedup_page_offers.insert(dedup_key).second) {
                    continue;
                }

                std::string base_key = norm_unit.empty() ? norm_op : (norm_op + "|" + norm_unit);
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
        }

        if (offers.empty()) {
            return std::nullopt;
        }

        return offers;
    }

}  // namespace prices