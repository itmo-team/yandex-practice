#pragma once

#include <algorithm>
#include <string>
#include <vector>

#include "modules/parser/text_utils.h"

namespace prices::parser_detail {

    enum class TableColRole {
        kUnknown,
        kService,
        kPrice,
        kUnit,
        kConditions,
        kNonPrice,
    };

    struct HtmlLine {
            std::string text;
            bool is_heading = false;
            bool is_table_row = false;
            bool has_price_attr = false;
            std::vector<std::string> cells;
            std::vector<TableColRole> cell_roles;
            std::vector<bool> cell_has_price_attr;
    };

    struct PageMetadata {
            std::string source_url;
            std::string title;
            std::string h1;
    };

    struct ParsedHtml {
            PageMetadata meta;
            std::vector<HtmlLine> lines;
    };

    namespace detail {

        inline bool is_skip_tag(const std::string& tag) {
            return tag == "noscript" || tag == "svg" || tag == "template" ||
                   tag == "del" || tag == "s" || tag == "strike";
        }

        inline bool is_noise_tag(const std::string& tag) {
            return tag == "nav" || tag == "footer";
        }

        inline bool is_heading_tag(const std::string& tag) {
            return tag == "h1" || tag == "h2" || tag == "h3" ||
                   tag == "h4" || tag == "h5" || tag == "h6";
        }

        inline bool is_block_tag(const std::string& tag) {
            return tag == "div" || tag == "p" || tag == "li" || tag == "ul" || tag == "ol" ||
                   tag == "section" || tag == "article" || tag == "header" || tag == "main" ||
                   tag == "aside" || tag == "br" || tag == "hr" || tag == "dt" || tag == "dd" ||
                   tag == "figcaption" || tag == "blockquote" || tag == "form" ||
                   is_heading_tag(tag);
        }

        inline bool is_void_tag(const std::string& tag) {
            return tag == "br" || tag == "hr" || tag == "img" || tag == "meta" ||
                   tag == "link" || tag == "input" || tag == "source" || tag == "wbr";
        }

        inline std::string get_attr(const std::string& tag_body, const std::string& attr_name) {
            std::string low_attr = ascii_lower(attr_name);
            size_t i = 0;
            while (i < tag_body.size()) {
                while (i < tag_body.size() && is_ascii_space(tag_body[i])) {
                    ++i;
                }
                if (i >= tag_body.size()) {
                    break;
                }
                if (tag_body[i] == '/' || tag_body[i] == '>') {
                    ++i;
                    continue;
                }

                size_t name_start = i;
                while (i < tag_body.size() && !is_ascii_space(tag_body[i]) &&
                       tag_body[i] != '=' && tag_body[i] != '/' && tag_body[i] != '>') {
                    ++i;
                }
                if (i == name_start) {
                    ++i;
                    continue;
                }

                std::string cur_name = ascii_lower(tag_body.substr(name_start, i - name_start));

                while (i < tag_body.size() && is_ascii_space(tag_body[i])) {
                    ++i;
                }
                std::string cur_val;
                if (i < tag_body.size() && tag_body[i] == '=') {
                    ++i;
                    while (i < tag_body.size() && is_ascii_space(tag_body[i])) {
                        ++i;
                    }
                    if (i < tag_body.size() && (tag_body[i] == '"' || tag_body[i] == '\'')) {
                        char q = tag_body[i++];
                        size_t val_start = i;
                        while (i < tag_body.size() && tag_body[i] != q) {
                            ++i;
                        }
                        cur_val = tag_body.substr(val_start, i - val_start);
                        if (i < tag_body.size() && tag_body[i] == q) {
                            ++i;
                        }
                    } else {
                        size_t val_start = i;
                        while (i < tag_body.size() && !is_ascii_space(tag_body[i]) && tag_body[i] != '>') {
                            ++i;
                        }
                        cur_val = tag_body.substr(val_start, i - val_start);
                    }
                }

                if (cur_name == low_attr) {
                    return cur_val;
                }
            }
            return "";
        }

        inline bool has_exact_class_token(const std::string& class_attr, const std::string& token) {
            size_t i = 0;
            while (i < class_attr.size()) {
                while (i < class_attr.size() && is_ascii_space(class_attr[i])) {
                    ++i;
                }
                if (i >= class_attr.size()) {
                    break;
                }
                size_t start = i;
                while (i < class_attr.size() && !is_ascii_space(class_attr[i])) {
                    ++i;
                }
                if (ascii_lower(class_attr.substr(start, i - start)) == token) {
                    return true;
                }
            }
            return false;
        }

        inline bool is_noise_class_container(const std::string& tag, const std::string& attrs) {
            if (!(tag == "div" || tag == "section" || tag == "ul" || tag == "li" ||
                  tag == "span" || tag == "aside")) {
                return false;
            }
            std::string cls = get_attr(attrs, "class");
            if (cls.empty()) {
                return false;
            }
            static const char* kNoiseClasses[] = {
                "old-price", "old_price", "price-old", "review-card",
                "reviews-list", "breadcrumbs", "breadcrumb"};
            for (const char* token : kNoiseClasses) {
                if (has_exact_class_token(cls, token)) {
                    return true;
                }
            }
            return false;
        }

        inline bool has_price_attr_in(const std::string& low_attrs) {
            return low_attrs.find("price") != std::string::npos ||
                   low_attrs.find("cost") != std::string::npos ||
                   low_attrs.find("tarif") != std::string::npos ||
                   low_attrs.find("amount") != std::string::npos;
        }

        inline TableColRole classify_header_cell(const std::string& cell) {
            std::string norm = normalize_for_match(cell);
            if (norm.empty()) {
                return TableColRole::kUnknown;
            }

            if (norm.find("№") != std::string::npos || norm == "n" || norm == "n п/п" ||
                contains_word(norm, "код") || contains_word(norm, "id") ||
                norm.find("артикул") != std::string::npos || norm.find("гарант") != std::string::npos ||
                norm.find("срок") != std::string::npos || norm.find("длительн") != std::string::npos ||
                norm.find("продолжительн") != std::string::npos || norm.find("время") != std::string::npos ||
                norm.find("кол-во") != std::string::npos || norm.find("количеств") != std::string::npos ||
                norm.find("рейтинг") != std::string::npos || norm.find("отзыв") != std::string::npos ||
                norm.find("категор") != std::string::npos || norm.find("раздел") != std::string::npos) {
                return TableColRole::kNonPrice;
            }
            if ((norm.find("мин.") != std::string::npos || contains_word(norm, "мин")) &&
                norm.find("цен") == std::string::npos && norm.find("стоим") == std::string::npos &&
                norm.find("заказ") == std::string::npos) {
                return TableColRole::kNonPrice;
            }

            if (norm.find("ед.") != std::string::npos || norm.find("единиц") != std::string::npos) {
                return TableColRole::kUnit;
            }
            if (norm.find("услов") != std::string::npos || norm.find("примечан") != std::string::npos ||
                norm.find("комментар") != std::string::npos || norm.find("мин. заказ") != std::string::npos ||
                norm.find("минимальный заказ") != std::string::npos) {
                return TableColRole::kConditions;
            }

            // Колонки "Работа", "Запчасти", "Материалы" в прайсах задают отдельные цены
            if (norm == "работа" || norm == "работы" || norm.find("стоимость работ") != std::string::npos ||
                norm.find("цена работ") != std::string::npos || norm == "запчасти" || norm == "детали" ||
                norm == "материалы" || norm == "комплектующие" || norm.find("стоимость запчаст") != std::string::npos) {
                return TableColRole::kPrice;
            }

            if (norm.find("цен") != std::string::npos || norm.find("стоим") != std::string::npos ||
                norm.find("прайс") != std::string::npos || norm.find("тариф") != std::string::npos ||
                norm.find("оплат") != std::string::npos || norm.find("руб") != std::string::npos ||
                norm.find("\xE2\x82\xBD") != std::string::npos || norm == "от" || norm == "до") {
                return TableColRole::kPrice;
            }

            if (norm.find("услуг") != std::string::npos || norm.find("наименован") != std::string::npos ||
                norm.find("операц") != std::string::npos || norm.find("назван") != std::string::npos ||
                norm.find("вид работ") != std::string::npos || norm.find("описан") != std::string::npos) {
                return TableColRole::kService;
            }
            return TableColRole::kUnknown;
        }

        inline bool looks_like_header_row(const std::vector<std::string>& cells, bool had_th) {
            if (cells.empty()) {
                return false;
            }
            if (had_th) {
                bool any_role = false;
                for (const auto& c : cells) {
                    if (classify_header_cell(c) != TableColRole::kUnknown) {
                        any_role = true;
                        break;
                    }
                }
                if (any_role) {
                    return true;
                }
                for (const auto& c : cells) {
                    for (char ch : c) {
                        if (is_ascii_digit(ch)) {
                            return false;
                        }
                    }
                }
                return true;
            }

            int recognized = 0;
            for (const auto& c : cells) {
                for (char ch : c) {
                    if (is_ascii_digit(ch)) {
                        return false;
                    }
                }
                if (classify_header_cell(c) != TableColRole::kUnknown) {
                    ++recognized;
                }
            }
            return recognized >= 2;
        }

        inline size_t skip_rawtext_tag_body(const std::string& html, size_t start_pos, const std::string& tag) {
            std::string close_pat = "</" + tag;
            size_t search_pos = start_pos;
            while (search_pos < html.size()) {
                size_t cand = html.find('<', search_pos);
                if (cand == std::string::npos) {
                    return html.size();
                }
                if (cand + close_pat.size() < html.size() &&
                    ascii_lower(html.substr(cand, close_pat.size())) == close_pat) {
                    char next_ch = html[cand + close_pat.size()];
                    if (next_ch == '>' || is_ascii_space(next_ch)) {
                        size_t close_gt = html.find('>', cand + close_pat.size());
                        return (close_gt == std::string::npos) ? html.size() : close_gt + 1;
                    }
                }
                search_pos = cand + 1;
            }
            return html.size();
        }

        struct TableState {
                std::vector<TableColRole> col_roles;
                std::vector<std::string> col_names;
                size_t row_idx = 0;
        };

        inline ParsedHtml parse_impl(const std::string& html, const std::string& fallback_source, bool skip_nav_footer) {
            ParsedHtml result;

            std::string canonical_url;
            std::string og_url;

            int skip_depth = 0;
            int noise_depth = 0;
            int class_skip_depth = 0;
            std::string class_skip_tag;

            bool in_head = false;
            bool in_title = false;
            bool in_h1 = false;
            bool in_tr = false;
            bool in_cell = false;
            bool cur_row_had_th = false;

            std::vector<TableState> table_stack;
            std::vector<std::string> cur_row_cells;
            std::vector<bool> cur_row_cell_price_attr;
            bool cur_cell_has_price_attr = false;

            std::string title_buf;
            std::string h1_buf;
            std::string cur_buf;
            bool cur_is_heading = false;
            bool cur_has_price_attr = false;

            auto flush_cell = [&]() {
                std::string clean = collapse_spaces(decode_html_entities(cur_buf));
                cur_row_cells.push_back(clean);
                cur_row_cell_price_attr.push_back(cur_cell_has_price_attr);
                cur_buf.clear();
                cur_cell_has_price_attr = false;
                in_cell = false;
            };

            auto flush_line = [&](bool force_table_row) {
                if (force_table_row) {
                    if (in_cell || !cur_buf.empty()) {
                        flush_cell();
                    }

                    bool any_nonempty = false;
                    for (const auto& c : cur_row_cells) {
                        if (!c.empty()) {
                            any_nonempty = true;
                            break;
                        }
                    }
                    if (!any_nonempty) {
                        cur_row_cells.clear();
                        cur_row_cell_price_attr.clear();
                        cur_row_had_th = false;
                        cur_is_heading = false;
                        cur_has_price_attr = false;
                        return;
                    }

                    TableState* cur_table = table_stack.empty() ? nullptr : &table_stack.back();
                    if (cur_table && cur_table->col_roles.empty() &&
                        looks_like_header_row(cur_row_cells, cur_row_had_th)) {
                        for (const auto& c : cur_row_cells) {
                            cur_table->col_roles.push_back(classify_header_cell(c));
                            cur_table->col_names.push_back(c);
                        }
                        ++cur_table->row_idx;
                        cur_row_cells.clear();
                        cur_row_cell_price_attr.clear();
                        cur_row_had_th = false;
                        cur_is_heading = false;
                        cur_has_price_attr = false;
                        return;
                    }

                    HtmlLine line;
                    line.is_table_row = true;
                    line.is_heading = false;
                    line.has_price_attr = cur_has_price_attr;

                    for (size_t idx = 0; idx < cur_row_cells.size(); ++idx) {
                        if (cur_row_cells[idx].empty()) {
                            continue;
                        }
                        if (!line.text.empty()) {
                            line.text += " | ";
                        }
                        line.text += cur_row_cells[idx];
                        line.cells.push_back(cur_row_cells[idx]);
                        line.cell_has_price_attr.push_back(cur_row_cell_price_attr[idx]);
                        TableColRole role = (cur_table && idx < cur_table->col_roles.size())
                                                ? cur_table->col_roles[idx]
                                                : TableColRole::kUnknown;
                        line.cell_roles.push_back(role);
                    }

                    if (cur_table) {
                        ++cur_table->row_idx;
                    }
                    if (!line.text.empty()) {
                        result.lines.push_back(std::move(line));
                    }
                    cur_row_cells.clear();
                    cur_row_cell_price_attr.clear();
                    cur_row_had_th = false;
                    cur_is_heading = false;
                    cur_has_price_attr = false;
                    return;
                }

                std::string decoded = decode_html_entities(cur_buf);
                std::string clean = collapse_spaces(decoded);
                while (!clean.empty() && (clean.front() == '|' || clean.back() == '|')) {
                    if (!clean.empty() && clean.front() == '|') {
                        clean.erase(clean.begin());
                    }
                    if (!clean.empty() && clean.back() == '|') {
                        clean.pop_back();
                    }
                    clean = trim(clean);
                }
                if (!clean.empty()) {
                    HtmlLine line;
                    line.text = clean;
                    line.is_heading = cur_is_heading;
                    line.is_table_row = false;
                    line.has_price_attr = cur_has_price_attr;
                    result.lines.push_back(std::move(line));
                }
                cur_buf.clear();
                cur_is_heading = false;
                cur_has_price_attr = false;
            };

            for (size_t i = 0; i < html.size();) {
                if (html.compare(i, 4, "<!--") == 0) {
                    size_t end_c = html.find("-->", i + 4);
                    i = (end_c == std::string::npos) ? html.size() : end_c + 3;
                    continue;
                }

                if (html[i] == '<') {
                    size_t j = i + 1;
                    char quote = 0;
                    char last_non_space = 0;
                    while (j < html.size()) {
                        char c = html[j];
                        if (quote != 0) {
                            if (c == quote) {
                                quote = 0;
                            }
                        } else {
                            if ((c == '"' || c == '\'') && last_non_space == '=') {
                                quote = c;
                            } else if (c == '>') {
                                break;
                            }
                        }
                        if (!is_ascii_space(c)) {
                            last_non_space = c;
                        }
                        ++j;
                    }
                    if (j >= html.size()) {
                        break;
                    }

                    std::string raw_tag = html.substr(i + 1, j - i - 1);
                    i = j + 1;

                    std::string t_trim = trim(raw_tag);
                    if (t_trim.empty() || t_trim[0] == '!') {
                        continue;
                    }

                    bool is_closing = (t_trim[0] == '/');
                    bool is_self_closing = (!t_trim.empty() && t_trim.back() == '/');
                    size_t name_start = is_closing ? 1 : 0;
                    while (name_start < t_trim.size() && is_ascii_space(t_trim[name_start])) {
                        ++name_start;
                    }
                    size_t name_end = name_start;
                    while (name_end < t_trim.size() && !is_ascii_space(t_trim[name_end]) &&
                           t_trim[name_end] != '/') {
                        ++name_end;
                    }
                    std::string tag = ascii_lower(t_trim.substr(name_start, name_end - name_start));
                    std::string attrs = (name_end < t_trim.size()) ? t_trim.substr(name_end) : "";
                    if (is_void_tag(tag)) {
                        is_self_closing = true;
                    }

                    if (!is_closing) {
                        if (tag == "link") {
                            std::string rel = ascii_lower(get_attr(attrs, "rel"));
                            if (rel.find("canonical") != std::string::npos && canonical_url.empty()) {
                                canonical_url = trim(get_attr(attrs, "href"));
                            }
                        } else if (tag == "meta") {
                            std::string prop = ascii_lower(get_attr(attrs, "property"));
                            std::string content = trim(get_attr(attrs, "content"));
                            if (prop == "og:url" && og_url.empty()) {
                                og_url = content;
                            }
                        }
                    }

                    if (tag == "head") {
                        in_head = !is_closing;
                        continue;
                    }
                    if (tag == "body") {
                        in_head = false;
                        continue;
                    }
                    if (tag == "title") {
                        in_title = !is_closing;
                        continue;
                    }

                    if (!is_closing && !is_self_closing && (tag == "script" || tag == "style")) {
                        i = skip_rawtext_tag_body(html, i, tag);
                        continue;
                    }

                    if (class_skip_depth > 0) {
                        if (tag == class_skip_tag) {
                            if (!is_closing && !is_self_closing) {
                                ++class_skip_depth;
                            } else if (is_closing) {
                                --class_skip_depth;
                            }
                        }
                        continue;
                    }

                    if (is_skip_tag(tag)) {
                        if (!is_closing && !is_self_closing) {
                            ++skip_depth;
                        } else if (is_closing && skip_depth > 0) {
                            --skip_depth;
                        }
                        continue;
                    }

                    if (skip_nav_footer && is_noise_tag(tag)) {
                        if (!is_closing && !is_self_closing) {
                            flush_line(in_tr);
                            in_tr = false;
                            ++noise_depth;
                        } else if (is_closing && noise_depth > 0) {
                            --noise_depth;
                        }
                        continue;
                    }

                    if (skip_depth > 0 || noise_depth > 0 || in_head) {
                        continue;
                    }

                    if (!is_closing && !is_self_closing && is_noise_class_container(tag, attrs)) {
                        flush_line(in_tr);
                        in_tr = false;
                        class_skip_tag = tag;
                        class_skip_depth = 1;
                        continue;
                    }

                    if (tag == "h1") {
                        in_h1 = !is_closing;
                    }

                    if (!is_closing) {
                        std::string low_attrs = ascii_lower(attrs);
                        bool price_hint = has_price_attr_in(low_attrs);
                        if (price_hint) {
                            cur_has_price_attr = true;
                            if (in_cell) {
                                cur_cell_has_price_attr = true;
                            }
                        }

                        if (tag == "table") {
                            if (in_tr) {
                                flush_line(true);
                                in_tr = false;
                            } else {
                                flush_line(false);
                            }
                            table_stack.push_back(TableState{});
                        } else if (tag == "tr") {
                            if (in_tr) {
                                flush_line(true);
                            } else {
                                flush_line(false);
                            }
                            in_tr = true;
                            in_cell = false;
                            cur_row_had_th = false;
                            cur_row_cells.clear();
                            cur_row_cell_price_attr.clear();
                        } else if (tag == "td" || tag == "th") {
                            if (!in_tr) {
                                flush_line(false);
                                in_tr = true;
                            } else if (in_cell) {
                                flush_cell();
                            }
                            in_cell = true;
                            cur_cell_has_price_attr = price_hint;
                            if (tag == "th") {
                                cur_row_had_th = true;
                            }
                        } else if (in_tr) {
                            if ((is_block_tag(tag) || tag == "br") &&
                                !cur_buf.empty() && !is_ascii_space(cur_buf.back())) {
                                cur_buf.push_back(' ');
                            }
                        } else if (is_heading_tag(tag)) {
                            flush_line(false);
                            cur_is_heading = true;
                        } else if (is_block_tag(tag)) {
                            flush_line(false);
                        }
                    } else {
                        if (tag == "td" || tag == "th") {
                            if (in_tr) {
                                flush_cell();
                            }
                        } else if (tag == "tr") {
                            if (in_tr) {
                                flush_line(true);
                                in_tr = false;
                            }
                        } else if (tag == "table") {
                            if (in_tr) {
                                flush_line(true);
                                in_tr = false;
                            }
                            if (!table_stack.empty()) {
                                table_stack.pop_back();
                            }
                        } else if (in_tr) {
                            if (is_block_tag(tag) && !cur_buf.empty() && !is_ascii_space(cur_buf.back())) {
                                cur_buf.push_back(' ');
                            }
                        } else if (is_heading_tag(tag)) {
                            cur_is_heading = true;
                            flush_line(false);
                        } else if (is_block_tag(tag)) {
                            flush_line(false);
                        } else if (tag == "span" || tag == "a" || tag == "button" || tag == "label") {
                            if (!cur_buf.empty() && !is_ascii_space(cur_buf.back())) {
                                cur_buf.push_back(' ');
                            }
                        }
                    }
                    continue;
                }

                size_t next_tag = html.find('<', i);
                std::string chunk = (next_tag == std::string::npos)
                                        ? html.substr(i)
                                        : html.substr(i, next_tag - i);
                i = (next_tag == std::string::npos) ? html.size() : next_tag;

                if (in_title) {
                    title_buf += chunk;
                }
                if (skip_depth == 0 && noise_depth == 0 && class_skip_depth == 0 && !in_head) {
                    cur_buf += chunk;
                    if (in_h1) {
                        h1_buf += chunk;
                    }
                }
            }

            flush_line(in_tr);

            result.meta.title = collapse_spaces(decode_html_entities(title_buf));
            result.meta.h1 = collapse_spaces(decode_html_entities(h1_buf));
            result.meta.source_url = !fallback_source.empty()
                                         ? fallback_source
                                         : (!canonical_url.empty() ? canonical_url : og_url);

            return result;
        }

    }  // namespace detail

    inline ParsedHtml parse_html_document(const std::string& html, const std::string& fallback_source) {
        ParsedHtml parsed = detail::parse_impl(html, fallback_source, true);
        if (parsed.lines.empty()) {
            parsed = detail::parse_impl(html, fallback_source, false);
        }
        return parsed;
    }

}  // namespace prices::parser_detail