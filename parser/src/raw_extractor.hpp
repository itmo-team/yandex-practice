#pragma once

#include "html_parser.hpp"
#include "text_utils.hpp"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace raw_extractor {

struct RawPriceMatch {
    bool found = false;
    std::string raw_price;        // Исходная цена (как на странице)
    std::string raw_unit;         // Исходная единица (только если явно написана в тексте!)
    std::string raw_conditions;   // Исходные условия (только если явно написаны в тексте!)
    std::string inline_service;   // Текст услуги на той же строке до цены
    std::string trailing_context; // Хвост строки после цены
};

namespace detail {

inline bool starts_with_at(const std::string& s, size_t pos, const std::string& prefix) {
    return pos + prefix.size() <= s.size() && s.compare(pos, prefix.size(), prefix) == 0;
}

inline size_t skip_spaces_fwd(const std::string& s, size_t pos) {
    while (pos < s.size() && text_utils::is_ascii_space(s[pos])) ++pos;
    return pos;
}

inline bool is_dash_at(const std::string& s, size_t pos, size_t& dash_len) {
    if (pos >= s.size()) return false;
    if (s[pos] == '-') { dash_len = 1; return true; }
    if (pos + 2 < s.size()) {
        unsigned char b0 = static_cast<unsigned char>(s[pos]);
        unsigned char b1 = static_cast<unsigned char>(s[pos + 1]);
        unsigned char b2 = static_cast<unsigned char>(s[pos + 2]);
        if (b0 == 0xE2 && ((b1 == 0x80 && (b2 == 0x93 || b2 == 0x94)) || (b1 == 0x88 && b2 == 0x92))) {
            dash_len = 3;
            return true;
        }
    }
    return false;
}

inline bool is_nonprice_prefix(const std::string& norm_line, size_t num_pos) {
    if (num_pos == 0) return false;
    size_t start = (num_pos > 16) ? num_pos - 16 : 0;
    std::string left = norm_line.substr(start, num_pos - start);
    return left.find("№") != std::string::npos || left.find("©") != std::string::npos ||
           left.find("ст.") != std::string::npos || left.find("инн") != std::string::npos ||
           left.find("огрн") != std::string::npos || left.find("тел.") != std::string::npos ||
           left.find("all-on-") != std::string::npos || left.find("zoom") != std::string::npos;
}

inline bool parse_number_at(const std::string& s,
                            const std::string& norm_s,
                            size_t pos,
                            long long& out_val,
                            size_t& out_end,
                            bool& had_space_sep) {
    if (pos >= s.size() || !text_utils::is_ascii_digit(s[pos])) return false;

    if (pos > 0) {
        char p = s[pos - 1];
        if (p == '+' || p == '.' || p == ':' || p == '/' || p == '#' || p == '_' || p == '-') return false;
        if (text_utils::is_ascii_alpha(p)) return false;
    }
    if (is_nonprice_prefix(norm_s, pos)) return false;

    size_t cur = pos;
    long long val = 0;
    size_t d_count = 0;
    while (cur < s.size() && text_utils::is_ascii_digit(s[cur])) {
        val = val * 10 + (s[cur] - '0');
        ++cur;
        ++d_count;
    }
    if (d_count == 0 || d_count > 7) return false;

    had_space_sep = false;
    if (d_count <= 3) {
        while (cur + 4 <= s.size() && s[cur] == ' ' &&
               text_utils::is_ascii_digit(s[cur + 1]) &&
               text_utils::is_ascii_digit(s[cur + 2]) &&
               text_utils::is_ascii_digit(s[cur + 3]) &&
               (cur + 4 >= s.size() || !text_utils::is_ascii_digit(s[cur + 4]))) {
            val = val * 1000 + (s[cur + 1] - '0') * 100 + (s[cur + 2] - '0') * 10 + (s[cur + 3] - '0');
            cur += 4;
            had_space_sep = true;
        }
    }

    if (cur < s.size()) {
        if (s[cur] == ':') return false;
        if (s[cur] == '.' || s[cur] == ',') {
            if (cur + 2 < s.size() && s[cur + 1] == '0' && s[cur + 2] == '0' &&
                (cur + 3 >= s.size() || (!text_utils::is_ascii_digit(s[cur + 3]) && s[cur + 3] != '.'))) {
                cur += 3;
            } else if (cur + 1 < s.size() && text_utils::is_ascii_digit(s[cur + 1])) {
                return false;
            }
        }
        if (cur < s.size() && s[cur] == '/' && cur + 1 < s.size() && text_utils::is_ascii_digit(s[cur + 1])) {
            return false;
        }
        if (cur + 3 < s.size() && s[cur] == '-' &&
            text_utils::is_ascii_digit(s[cur + 1]) && text_utils::is_ascii_digit(s[cur + 2]) &&
            s[cur + 3] == '-') {
            return false;
        }
        if (cur < s.size() && text_utils::is_ascii_alpha(s[cur])) {
            std::string low_tail = text_utils::ascii_lower(s.substr(cur, 4));
            if (!(low_tail.rfind("rub", 0) == 0 || low_tail.rfind("rur", 0) == 0)) return false;
        }
    }

    out_val = val;
    out_end = cur;
    return true;
}

inline bool check_currency_after(const std::string& s, size_t pos, size_t& end_pos) {
    size_t p = skip_spaces_fwd(s, pos);
    if (p >= s.size()) return false;

    if (starts_with_at(s, p, "\xE2\x82\xBD")) { // ₽
        end_pos = p + 3;
        return true;
    }

    std::string tail = text_utils::utf8_to_lower_ru(s.substr(p, std::min<size_t>(s.size() - p, 24)));
    static const char* kRubWords[] = { "рублей", "рубля", "руб.", "руб", "rub", "rur" };
    for (const char* w : kRubWords) {
        std::string ws(w);
        if (tail.rfind(ws, 0) == 0) {
            size_t len = ws.size();
            if (ws.back() == '.' || text_utils::is_boundary_after(tail, len)) {
                end_pos = p + len;
                return true;
            }
        }
    }

    if (tail.rfind("р.", 0) == 0) { end_pos = p + 3; return true; }
    if (tail.rfind("р", 0) == 0 && (tail.size() == 2 || tail[2] == ' ' || tail[2] == '/' || tail[2] == ',')) {
        end_pos = p + 2;
        return true;
    }

    return false;
}

inline bool has_nonprice_unit_after(const std::string& s, size_t pos) {
    size_t p = skip_spaces_fwd(s, pos);
    if (p >= s.size()) return false;
    if (s[p] == '/' || s[p] == '-') p = skip_spaces_fwd(s, p + 1);

    std::string tail = text_utils::normalize_for_match(s.substr(p, std::min<size_t>(s.size() - p, 36)));
    static const char* kStopPrefixes[] = {
        "мин", "час", "сек", "дн", "дня", "дне", "нед", "мес", "год", "лет",
        "прием", "отзыв", "мм", "см", "мг", "мл", "кг", "шт", "ед",
        "этап", "имплант", "зуб", "бал", "гр", "раз", "день", "чел", "пациент"
    };
    if (!tail.empty() && tail[0] == '%') return true;
    for (const char* st : kStopPrefixes) {
        if (tail.rfind(st, 0) == 0) return true;
    }
    return false;
}

inline bool detect_prefix_keyword(const std::string& s,
                                  size_t num_pos,
                                  std::string& out_kw,
                                  size_t& out_kw_start) {
    size_t p = num_pos;
    while (p > 0 && text_utils::is_ascii_space(s[p - 1])) --p;
    if (p >= 4) {
        std::string cand = text_utils::normalize_for_match(s.substr(p - 4, 4));
        if ((cand == "от" || cand == "до") && text_utils::is_boundary_before(s, p - 4)) {
            out_kw = cand;
            out_kw_start = p - 4;
            return true;
        }
    }
    return false;
}

inline std::string clean_inline_service(std::string s) {
    s = text_utils::trim(s);
    while (!s.empty()) {
        size_t len = s.size();
        char c = s.back();
        if (c == '|' || c == ':' || c == '-' || c == ' ') {
            s.pop_back();
            continue;
        }
        if (len >= 3) {
            size_t dlen = 0;
            if (is_dash_at(s, len - 3, dlen)) {
                s.erase(len - 3);
                continue;
            }
        }
        break;
    }
    s = text_utils::trim(s);
    std::string norm = text_utils::normalize_for_match(s);
    if (norm == "цена" || norm == "стоимость" || norm == "подробнее" ||
        norm == "записаться" || norm == "подробнее записаться") {
        return "";
    }
    return s;
}

inline bool is_noise_price_line(const std::string& norm) {
    return norm.find("гк рф") != std::string::npos ||
           norm.find("публичной офертой") != std::string::npos ||
           norm.rfind("©", 0) == 0 ||
           norm.rfind("обновлено:", 0) == 0;
}

inline bool is_standalone_price_segment(const std::string& full_line,
                                        size_t match_start,
                                        size_t match_end,
                                        bool is_table_row,
                                        bool has_price_attr) {
    if (has_price_attr) return true;

    std::string left = text_utils::normalize_for_match(full_line.substr(0, match_start));
    std::string right = text_utils::normalize_for_match(full_line.substr(match_end));

    for (const char* btn : { "записаться", "подробнее", "заказать", "выбрать" }) {
        size_t p = right.find(btn);
        if (p != std::string::npos) right.erase(p, std::string(btn).size());
    }
    right = text_utils::trim(right);

    if (!right.empty()) return false;
    if (left.empty() || left == "цена" || left == "стоимость" || left == "цена:") return true;

    if (is_table_row) {
        size_t pipe = full_line.rfind('|', match_start);
        if (pipe != std::string::npos) {
            std::string after_pipe = text_utils::trim(full_line.substr(pipe + 1, match_start - pipe - 1));
            if (after_pipe.empty()) return true;
        }
    }
    return false;
}

} // namespace detail

// Извлекает только явно указанную на странице единицу (без догадок)
inline std::string extract_explicit_raw_unit(const std::string& text) {
    std::string norm = text_utils::normalize_for_match(text);
    if (norm.find("1-3 зуб") != std::string::npos || norm.find("1–3 зуб") != std::string::npos) return "1-3 зуба";
    if (norm.find("две челюсти") != std::string::npos || norm.find("обе челюсти") != std::string::npos ||
        norm.find("2 челюст") != std::string::npos) return "2 челюсти";
    if (norm.find("1 челюст") != std::string::npos || norm.find("за челюст") != std::string::npos ||
        norm.find("/ челюст") != std::string::npos) return "1 челюсть";
    if (norm.find("полость рта") != std::string::npos || norm.find("полости рта") != std::string::npos) {
        return "полость рта";
    }
    if (norm.find("/ час") != std::string::npos || norm.find("за час") != std::string::npos ||
        norm.find("в час") != std::string::npos) return "1 час";
    if (norm.find("1 зуб") != std::string::npos || norm.find("за зуб") != std::string::npos ||
        norm.find("/ зуб") != std::string::npos || norm.find("одного зуба") != std::string::npos) {
        return "1 зуб";
    }
    if (norm.find("1 снимок") != std::string::npos || norm.find("за снимок") != std::string::npos ||
        norm.find("/ снимок") != std::string::npos) return "1 снимок";
    return "";
}

// Извлекает только явно указанные в тексте условия (без догадок)
inline std::string extract_explicit_raw_conditions(const std::string& text) {
    std::string norm = text_utils::normalize_for_match(text);
    std::vector<std::string> conds;
    if (norm.find("под ключ") != std::string::npos || norm.find("все включено") != std::string::npos) {
        conds.push_back("под ключ");
    }
    if (norm.find("анестез") != std::string::npos &&
        (norm.find("отдельно") != std::string::npos || norm.find("без ") != std::string::npos)) {
        conds.push_back("анестезия отдельно");
    }
    if (norm.find("диагностик") != std::string::npos && norm.find("отдельно") != std::string::npos) {
        conds.push_back("диагностика отдельно");
    }
    if (norm.find("коронк") != std::string::npos &&
        (norm.find("отдельно") != std::string::npos || norm.find("без коронк") != std::string::npos)) {
        conds.push_back("коронка отдельно");
    }
    if (norm.find("материал") != std::string::npos && norm.find("отдельно") != std::string::npos) {
        conds.push_back("материал отдельно");
    }
    if (norm.find("при лечении") != std::string::npos) conds.push_back("при лечении");
    else if (norm.find("при условии") != std::string::npos) conds.push_back("при условии");

    std::string joined;
    for (size_t i = 0; i < conds.size(); ++i) {
        if (i > 0) joined += "; ";
        joined += conds[i];
    }
    return joined;
}

inline RawPriceMatch extract_raw_price_from_line(const html_parser::HtmlLine& line) {
    RawPriceMatch best;
    const std::string& s = line.text;
    std::string norm = text_utils::normalize_for_match(s);
    if (s.empty() || detail::is_noise_price_line(norm)) return best;

    int best_score = -1;

    for (size_t i = 0; i < s.size(); ++i) {
        if (!text_utils::is_ascii_digit(s[i])) continue;

        long long n1 = 0;
        size_t n1_end = 0;
        bool had_sp1 = false;
        if (!detail::parse_number_at(s, norm, i, n1, n1_end, had_sp1)) continue;

        std::string kw;
        size_t match_start = i;
        detail::detect_prefix_keyword(s, i, kw, match_start);

        bool is_range = false;
        long long n2 = 0;
        size_t match_num_end = n1_end;

        size_t after_n1 = detail::skip_spaces_fwd(s, n1_end);
        size_t sep_end = after_n1;
        size_t dlen = 0;
        bool has_range_sep = false;

        if (detail::is_dash_at(s, after_n1, dlen)) {
            has_range_sep = true;
            sep_end = detail::skip_spaces_fwd(s, after_n1 + dlen);
        } else if (after_n1 + 4 <= s.size()) {
            std::string maybe_do = text_utils::normalize_for_match(s.substr(after_n1, 4));
            if (maybe_do == "до" && text_utils::is_boundary_after(s, after_n1 + 4)) {
                has_range_sep = true;
                sep_end = detail::skip_spaces_fwd(s, after_n1 + 4);
            }
        }

        if (has_range_sep && sep_end < s.size() && text_utils::is_ascii_digit(s[sep_end])) {
            long long cand_n2 = 0;
            size_t cand_n2_end = 0;
            bool cand_sp2 = false;
            if (detail::parse_number_at(s, norm, sep_end, cand_n2, cand_n2_end, cand_sp2) && cand_n2 >= n1) {
                is_range = true;
                n2 = cand_n2;
                match_num_end = cand_n2_end;
            }
        }

        size_t cur_end = match_num_end;
        bool has_currency = detail::check_currency_after(s, match_num_end, cur_end);

        if (!has_currency && detail::has_nonprice_unit_after(s, match_num_end)) {
            i = match_num_end;
            continue;
        }

        if (!has_currency) {
            bool standalone = detail::is_standalone_price_segment(
                s, match_start, cur_end, line.is_table_row, line.has_price_attr
            );
            if (!standalone || n1 < 100 || n1 > 10000000) {
                i = match_num_end;
                continue;
            }
            if (!is_range && kw.empty() && !had_sp1 && n1 >= 1990 && n1 <= 2035) {
                i = match_num_end;
                continue;
            }
        }

        if (is_range && !has_currency && (n2 < 100 || n2 > 10000000)) {
            i = match_num_end;
            continue;
        }

        int score = (has_currency ? 10 : 1) + (is_range ? 2 : 0) + (!kw.empty() ? 1 : 0);
        if (score > best_score) {
            best_score = score;
            best.found = true;
            best.raw_price = text_utils::trim(s.substr(match_start, cur_end - match_start));
            best.inline_service = detail::clean_inline_service(s.substr(0, match_start));
            best.trailing_context = text_utils::trim(s.substr(cur_end));
            best.raw_unit = extract_explicit_raw_unit(best.inline_service + " " + best.trailing_context);
            best.raw_conditions = extract_explicit_raw_conditions(best.inline_service + " " + best.trailing_context);
        }

        i = cur_end;
    }

    if (best.found) return best;

    // Бесплатно
    if (text_utils::contains_word(norm, "бесплатно") &&
        norm.find("парковк") == std::string::npos &&
        norm.find("wi-fi") == std::string::npos &&
        text_utils::utf8_char_count(s) <= 130) {
        size_t pos = norm.find("бесплатно");
        bool valid_free = line.is_table_row || line.has_price_attr ||
                          norm.find("при ") != std::string::npos ||
                          norm == "бесплатно" || s.find('|') != std::string::npos;
        if (valid_free) {
            best.found = true;
            best.raw_price = "бесплатно";
            size_t pipe = s.rfind('|');
            if (pipe != std::string::npos) {
                best.inline_service = detail::clean_inline_service(s.substr(0, pipe));
                best.raw_price = text_utils::trim(s.substr(pipe + 1));
            } else if (pos > 0) {
                best.inline_service = detail::clean_inline_service(s.substr(0, std::min(pos, s.size())));
            }
            best.raw_unit = extract_explicit_raw_unit(s);
            best.raw_conditions = extract_explicit_raw_conditions(s);
            return best;
        }
    }

    // По договорённости (без ложного "индивидуально" в статьях)
    static const char* kNegotiable[] = {
        "по договоренности", "цена по запросу", "стоимость по запросу", "договорная"
    };
    for (const char* pat : kNegotiable) {
        if (norm.find(pat) != std::string::npos && text_utils::utf8_char_count(s) <= 130) {
            best.found = true;
            best.raw_price = pat;
            size_t pipe = s.rfind('|');
            if (pipe != std::string::npos) {
                best.inline_service = detail::clean_inline_service(s.substr(0, pipe));
                best.raw_price = text_utils::trim(s.substr(pipe + 1));
            }
            best.raw_unit = extract_explicit_raw_unit(s);
            best.raw_conditions = extract_explicit_raw_conditions(s);
            return best;
        }
    }

    return best;
}

} // namespace raw_extractor