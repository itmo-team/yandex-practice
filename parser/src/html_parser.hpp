#pragma once

#include "text_utils.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace html_parser {

struct HtmlLine {
    std::string text;
    bool is_heading = false;
    bool is_table_row = false;
    bool has_price_attr = false;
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
    // del/s/strike пропускаем, чтобы старая зачёркнутая цена не перекрывала актуальную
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
    std::string low_attr = text_utils::ascii_lower(attr_name);
    size_t i = 0;
    while (i < tag_body.size()) {
        while (i < tag_body.size() && text_utils::is_ascii_space(tag_body[i])) ++i;
        if (i >= tag_body.size()) break;
        if (tag_body[i] == '/' || tag_body[i] == '>') { ++i; continue; }

        size_t name_start = i;
        while (i < tag_body.size() && !text_utils::is_ascii_space(tag_body[i]) &&
               tag_body[i] != '=' && tag_body[i] != '/' && tag_body[i] != '>') {
            ++i;
        }
        if (i == name_start) { ++i; continue; }

        std::string cur_name = text_utils::ascii_lower(tag_body.substr(name_start, i - name_start));

        while (i < tag_body.size() && text_utils::is_ascii_space(tag_body[i])) ++i;
        std::string cur_val;
        if (i < tag_body.size() && tag_body[i] == '=') {
            ++i;
            while (i < tag_body.size() && text_utils::is_ascii_space(tag_body[i])) ++i;
            if (i < tag_body.size() && (tag_body[i] == '"' || tag_body[i] == '\'')) {
                char q = tag_body[i++];
                size_t val_start = i;
                while (i < tag_body.size() && tag_body[i] != q) ++i;
                cur_val = tag_body.substr(val_start, i - val_start);
                if (i < tag_body.size() && tag_body[i] == q) ++i;
            } else {
                size_t val_start = i;
                while (i < tag_body.size() && !text_utils::is_ascii_space(tag_body[i]) && tag_body[i] != '>') {
                    ++i;
                }
                cur_val = tag_body.substr(val_start, i - val_start);
            }
        }

        if (cur_name == low_attr) return cur_val;
    }
    return "";
}

inline std::string extract_saved_url_comment(const std::string& html) {
    std::string head_part = html.substr(0, std::min<size_t>(html.size(), 4096));
    std::string low = text_utils::ascii_lower(head_part);

    size_t pos = low.find("saved from url=");
    if (pos != std::string::npos) {
        size_t rparen = head_part.find(')', pos);
        if (rparen != std::string::npos) {
            size_t u_start = rparen + 1;
            while (u_start < head_part.size() && text_utils::is_ascii_space(head_part[u_start])) ++u_start;
            size_t u_end = u_start;
            while (u_end < head_part.size() && !text_utils::is_ascii_space(head_part[u_end]) &&
                   head_part.compare(u_end, 3, "-->") != 0) {
                ++u_end;
            }
            std::string url = head_part.substr(u_start, u_end - u_start);
            if (url.find("http") == 0) return url;
        }
    }

    pos = low.find("source:");
    if (pos != std::string::npos) {
        size_t u_start = pos + 7;
        while (u_start < head_part.size() && text_utils::is_ascii_space(head_part[u_start])) ++u_start;
        size_t u_end = u_start;
        while (u_end < head_part.size() && !text_utils::is_ascii_space(head_part[u_end]) &&
               head_part.compare(u_end, 3, "-->") != 0) {
            ++u_end;
        }
        std::string url = head_part.substr(u_start, u_end - u_start);
        if (url.find("http") == 0) return url;
    }

    return "";
}

inline size_t skip_rawtext_tag_body(const std::string& html, size_t start_pos, const std::string& tag) {
    std::string close_pat = "</" + tag;
    size_t search_pos = start_pos;
    while (search_pos < html.size()) {
        size_t cand = html.find('<', search_pos);
        if (cand == std::string::npos) return html.size();
        if (cand + close_pat.size() < html.size() &&
            text_utils::ascii_lower(html.substr(cand, close_pat.size())) == close_pat) {
            char next_ch = html[cand + close_pat.size()];
            if (next_ch == '>' || text_utils::is_ascii_space(next_ch)) {
                size_t close_gt = html.find('>', cand + close_pat.size());
                return (close_gt == std::string::npos) ? html.size() : close_gt + 1;
            }
        }
        search_pos = cand + 1;
    }
    return html.size();
}

inline ParsedHtml parse_impl(const std::string& html,
                             const std::string& fallback_source,
                             bool skip_nav_footer) {
    ParsedHtml result;

    std::string saved_url = extract_saved_url_comment(html);
    std::string canonical_url;
    std::string og_url;

    int skip_depth = 0;
    int noise_depth = 0;
    bool in_head = false;
    bool in_title = false;
    bool in_h1 = false;
    bool in_tr = false;

    std::string title_buf;
    std::string h1_buf;

    std::string cur_buf;
    bool cur_is_heading = false;
    bool cur_has_price_attr = false;

    auto flush_line = [&](bool force_table_row) {
        std::string decoded = text_utils::decode_html_entities(cur_buf);
        std::string clean = text_utils::collapse_spaces(decoded);
        while (!clean.empty() && (clean.front() == '|' || clean.back() == '|')) {
            if (!clean.empty() && clean.front() == '|') clean.erase(clean.begin());
            if (!clean.empty() && clean.back() == '|') clean.pop_back();
            clean = text_utils::trim(clean);
        }
        if (!clean.empty()) {
            HtmlLine line;
            line.text = clean;
            line.is_heading = cur_is_heading;
            line.is_table_row = force_table_row;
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
                    if (c == quote) quote = 0;
                } else {
                    if ((c == '"' || c == '\'') && last_non_space == '=') quote = c;
                    else if (c == '>') break;
                }
                if (!text_utils::is_ascii_space(c)) last_non_space = c;
                ++j;
            }
            if (j >= html.size()) break;

            std::string raw_tag = html.substr(i + 1, j - i - 1);
            i = j + 1;

            std::string t_trim = text_utils::trim(raw_tag);
            if (t_trim.empty() || t_trim[0] == '!') continue;

            bool is_closing = (t_trim[0] == '/');
            bool is_self_closing = (!t_trim.empty() && t_trim.back() == '/');
            size_t name_start = is_closing ? 1 : 0;
            while (name_start < t_trim.size() && text_utils::is_ascii_space(t_trim[name_start])) {
                ++name_start;
            }
            size_t name_end = name_start;
            while (name_end < t_trim.size() && !text_utils::is_ascii_space(t_trim[name_end]) &&
                   t_trim[name_end] != '/') {
                ++name_end;
            }
            std::string tag = text_utils::ascii_lower(t_trim.substr(name_start, name_end - name_start));
            std::string attrs = (name_end < t_trim.size()) ? t_trim.substr(name_end) : "";
            if (is_void_tag(tag)) is_self_closing = true;

            if (!is_closing) {
                if (tag == "link") {
                    std::string rel = text_utils::ascii_lower(get_attr(attrs, "rel"));
                    if (rel.find("canonical") != std::string::npos && canonical_url.empty()) {
                        canonical_url = text_utils::trim(get_attr(attrs, "href"));
                    }
                } else if (tag == "meta") {
                    std::string prop = text_utils::ascii_lower(get_attr(attrs, "property"));
                    std::string content = text_utils::trim(get_attr(attrs, "content"));
                    if (prop == "og:url" && og_url.empty()) og_url = content;
                }
            }

            if (tag == "head") { in_head = !is_closing; continue; }
            if (tag == "body") { in_head = false; continue; }
            if (tag == "title") { in_title = !is_closing; continue; }

            if (!is_closing && !is_self_closing && (tag == "script" || tag == "style")) {
                i = skip_rawtext_tag_body(html, i, tag);
                continue;
            }

            if (is_skip_tag(tag)) {
                if (!is_closing && !is_self_closing) ++skip_depth;
                else if (is_closing && skip_depth > 0) --skip_depth;
                continue;
            }

            if (skip_nav_footer && is_noise_tag(tag)) {
                if (!is_closing && !is_self_closing) {
                    flush_line(in_tr);
                    ++noise_depth;
                } else if (is_closing && noise_depth > 0) {
                    --noise_depth;
                }
                continue;
            }

            if (skip_depth > 0 || noise_depth > 0 || in_head) continue;

            if (tag == "h1") in_h1 = !is_closing;

            if (!is_closing) {
                std::string low_attrs = text_utils::ascii_lower(attrs);
                if (low_attrs.find("price") != std::string::npos ||
                    low_attrs.find("cost") != std::string::npos ||
                    low_attrs.find("tarif") != std::string::npos ||
                    low_attrs.find("amount") != std::string::npos) {
                    cur_has_price_attr = true;
                }
                if (is_heading_tag(tag)) {
                    flush_line(false);
                    cur_is_heading = true;
                } else if (tag == "tr") {
                    flush_line(false);
                    in_tr = true;
                } else if (is_block_tag(tag)) {
                    flush_line(false);
                }
            } else {
                if (tag == "td" || tag == "th") {
                    std::string trimmed_cur = text_utils::trim(cur_buf);
                    if (!trimmed_cur.empty() && trimmed_cur.back() != '|') cur_buf += " | ";
                } else if (tag == "tr" || tag == "table") {
                    flush_line(in_tr);
                    in_tr = false;
                } else if (is_heading_tag(tag)) {
                    cur_is_heading = true;
                    flush_line(false);
                } else if (is_block_tag(tag)) {
                    flush_line(false);
                } else if (tag == "span" || tag == "a" || tag == "button" || tag == "label") {
                    if (!cur_buf.empty() && !text_utils::is_ascii_space(cur_buf.back())) {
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

        if (in_title) title_buf += chunk;
        if (skip_depth == 0 && noise_depth == 0 && !in_head) {
            cur_buf += chunk;
            if (in_h1) h1_buf += chunk;
        }
    }

    flush_line(in_tr);

    result.meta.title = text_utils::collapse_spaces(text_utils::decode_html_entities(title_buf));
    result.meta.h1 = text_utils::collapse_spaces(text_utils::decode_html_entities(h1_buf));

    if (!saved_url.empty()) result.meta.source_url = saved_url;
    else if (!canonical_url.empty()) result.meta.source_url = canonical_url;
    else if (!og_url.empty()) result.meta.source_url = og_url;
    else result.meta.source_url = fallback_source;

    return result;
}

} // namespace detail

inline ParsedHtml parse_html_document(const std::string& html, const std::string& fallback_source) {
    ParsedHtml parsed = detail::parse_impl(html, fallback_source, true);
    if (parsed.lines.empty()) {
        parsed = detail::parse_impl(html, fallback_source, false);
    }
    return parsed;
}

} // namespace html_parser