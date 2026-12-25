#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "modules/parser/html_parser.h"
#include "modules/parser/text_utils.h"

namespace prices::parser_detail {

    struct RawPriceMatch {
            bool found = false;
            std::string raw_price;
            std::string raw_unit;
            std::string raw_conditions;
            std::string inline_service;
            std::string trailing_context;
    };

    inline std::string extract_explicit_raw_unit(const std::string& text);
    inline std::string extract_explicit_raw_conditions(const std::string& text);

    namespace detail {

        inline bool starts_with_at(const std::string& s, size_t pos, const std::string& prefix) {
            return pos + prefix.size() <= s.size() && s.compare(pos, prefix.size(), prefix) == 0;
        }

        inline size_t skip_spaces_fwd(const std::string& s, size_t pos) {
            while (pos < s.size() && is_ascii_space(s[pos])) {
                ++pos;
            }
            return pos;
        }

        inline bool is_dash_at(const std::string& s, size_t pos, size_t& dash_len) {
            if (pos >= s.size()) {
                return false;
            }
            if (s[pos] == '-') {
                dash_len = 1;
                return true;
            }
            if (pos + 2 < s.size()) {
                unsigned char b0 = static_cast<unsigned char>(s[pos]);
                unsigned char b1 = static_cast<unsigned char>(s[pos + 1]);
                unsigned char b2 = static_cast<unsigned char>(s[pos + 2]);
                if (b0 == 0xE2 && ((b1 == 0x80 && (b2 == 0x93 || b2 == 0x94)) ||
                                   (b1 == 0x88 && b2 == 0x92))) {
                    dash_len = 3;
                    return true;
                }
            }
            return false;
        }

        inline bool check_currency_after(const std::string& s, size_t pos, size_t& end_pos) {
            size_t p = skip_spaces_fwd(s, pos);
            if (p >= s.size()) {
                return false;
            }

            if (starts_with_at(s, p, "\xE2\x82\xBD")) {  // ₽
                end_pos = p + 3;
                return true;
            }

            std::string tail = utf8_to_lower_ru(s.substr(p, std::min<size_t>(s.size() - p, 32)));

            static const char* kThousWords[] = {
                "тыс. рублей", "тыс. рубля", "тыс. руб.", "тыс. руб",
                "тыс. р.", "тыс. \xE2\x82\xBD", "тыс \xE2\x82\xBD",
                "тыс руб.", "тыс руб", "т.р.", "т. р."};
            for (const char* w : kThousWords) {
                std::string ws(w);
                if (tail.rfind(ws, 0) == 0) {
                    size_t len = ws.size();
                    if (ws.back() == '.' || ws.back() == '\xBD' || is_boundary_after(tail, len)) {
                        end_pos = p + len;
                        return true;
                    }
                }
            }

            static const char* kRubWords[] = {"рублей", "рубля", "руб.", "руб", "rub", "rur"};
            for (const char* w : kRubWords) {
                std::string ws(w);
                if (tail.rfind(ws, 0) == 0) {
                    size_t len = ws.size();
                    if (ws.back() == '.' || is_boundary_after(tail, len)) {
                        end_pos = p + len;
                        return true;
                    }
                }
            }

            if (tail.rfind("р.", 0) == 0) {
                end_pos = p + 3;
                return true;
            }
            if (tail.rfind("р", 0) == 0 && is_boundary_after(tail, 2)) {
                end_pos = p + 2;
                return true;
            }

            return false;
        }

        inline bool check_currency_prefix_before(const std::string& s, size_t num_pos, size_t& cur_start) {
            size_t p = num_pos;
            while (p > 0 && is_ascii_space(s[p - 1])) {
                --p;
            }
            if (p >= 3 && starts_with_at(s, p - 3, "\xE2\x82\xBD")) {
                cur_start = p - 3;
                return true;
            }
            if (p >= 4) {
                std::string low4 = ascii_lower(s.substr(p - 4, 4));
                if (low4 == "руб." || low4 == "руб ") {
                    cur_start = p - 4;
                    return true;
                }
            }
            if (p >= 2) {
                std::string low2 = ascii_lower(s.substr(p - 2, 2));
                if (low2 == "р." || low2 == "р ") {
                    cur_start = p - 2;
                    return true;
                }
            }
            return false;
        }

        inline bool is_nonprice_prefix(const std::string& norm_line, size_t num_pos) {
            if (num_pos == 0) {
                return false;
            }
            size_t start = (num_pos > 18) ? num_pos - 18 : 0;
            std::string left = norm_line.substr(start, num_pos - start);
            return left.find("№") != std::string::npos || left.find("©") != std::string::npos ||
                   left.find("ст.") != std::string::npos || left.find("инн") != std::string::npos ||
                   left.find("огрн") != std::string::npos || left.find("тел.") != std::string::npos ||
                   left.find("тел:") != std::string::npos || left.find("тел ") != std::string::npos ||
                   left.find("арт.") != std::string::npos || left.find("арт ") != std::string::npos ||
                   left.find("код ") != std::string::npos || left.find("all-on-") != std::string::npos ||
                   left.find("zoom") != std::string::npos;
        }

        inline bool parse_number_at(const std::string& s, const std::string& norm_s, size_t pos, long long& out_kopecks, size_t& out_end, bool& had_thousands_sep, bool& has_fraction, bool allow_leading_dash = false) {
            if (pos >= s.size() || !is_ascii_digit(s[pos])) {
                return false;
            }

            if (pos > 0) {
                char p = s[pos - 1];
                if (p == '+' || p == '.' || p == ',' || p == ':' || p == '/' ||
                    p == '#' || p == '_') {
                    return false;
                }
                if (p == '-' && !allow_leading_dash) {
                    return false;
                }
                if (is_ascii_alpha(p)) {
                    return false;
                }
            }
            if (is_nonprice_prefix(norm_s, pos)) {
                return false;
            }

            size_t cur = pos;
            long long val = 0;
            size_t d_count = 0;
            while (cur < s.size() && is_ascii_digit(s[cur])) {
                val = val * 10 + (s[cur] - '0');
                ++cur;
                ++d_count;
            }
            if (d_count == 0 || d_count > 7) {
                return false;
            }

            had_thousands_sep = false;
            has_fraction = false;

            if (d_count <= 3) {
                while (cur + 4 <= s.size()) {
                    char sep = s[cur];
                    if (sep != ' ' && sep != '.' && sep != ',') {
                        break;
                    }
                    if (!(is_ascii_digit(s[cur + 1]) &&
                          is_ascii_digit(s[cur + 2]) &&
                          is_ascii_digit(s[cur + 3]))) {
                        break;
                    }
                    if (cur + 4 < s.size() && is_ascii_digit(s[cur + 4])) {
                        break;
                    }
                    if (sep == '.' || sep == ',') {
                        bool next_is_other_dec = (cur + 4 < s.size()) &&
                                                 ((sep == '.' && s[cur + 4] == ',') || (sep == ',' && s[cur + 4] == '.'));
                        bool next_is_same_sep_3 = (cur + 8 <= s.size() && s[cur + 4] == sep && is_ascii_digit(s[cur + 5]) && is_ascii_digit(s[cur + 6]) && is_ascii_digit(s[cur + 7]));
                        size_t dummy = 0;
                        if (!next_is_other_dec && !next_is_same_sep_3 &&
                            !check_currency_after(s, cur + 4, dummy)) {
                            break;
                        }
                    }
                    val = val * 1000 + (s[cur + 1] - '0') * 100 + (s[cur + 2] - '0') * 10 +
                          (s[cur + 3] - '0');
                    cur += 4;
                    had_thousands_sep = true;
                }
            }

            long long frac_kopecks = 0;
            if (cur < s.size() && (s[cur] == '.' || s[cur] == ',')) {
                if (s[cur] == '.' && cur + 3 < s.size() &&
                    is_ascii_digit(s[cur + 1]) && is_ascii_digit(s[cur + 2]) &&
                    s[cur + 3] == '.') {
                    return false;
                }

                size_t dec_start = cur + 1;
                size_t dec_end = dec_start;
                while (dec_end < s.size() && is_ascii_digit(s[dec_end])) {
                    ++dec_end;
                }
                size_t dec_len = dec_end - dec_start;

                if (dec_len == 1 || dec_len == 2) {
                    if (dec_end < s.size() && (s[dec_end] == '.' || s[dec_end] == ',')) {
                        return false;
                    }
                    has_fraction = true;
                    if (dec_len == 1) {
                        frac_kopecks = (s[dec_start] - '0') * 10;
                    } else {
                        frac_kopecks = (s[dec_start] - '0') * 10 + (s[dec_start + 1] - '0');
                    }
                    cur = dec_end;
                } else if (dec_len >= 3) {
                    return false;
                }
            }

            if (cur < s.size()) {
                if (s[cur] == ':') {
                    return false;
                }
                if (s[cur] == '/' && cur + 1 < s.size() && is_ascii_digit(s[cur + 1])) {
                    return false;
                }
                size_t after_sp = skip_spaces_fwd(s, cur);
                if (after_sp < s.size() && s[after_sp] == '/') {
                    size_t after_sl = skip_spaces_fwd(s, after_sp + 1);
                    if (after_sl < s.size() && is_ascii_digit(s[after_sl])) {
                        return false;
                    }
                }
                if (cur + 3 < s.size() && s[cur] == '-' &&
                    is_ascii_digit(s[cur + 1]) && is_ascii_digit(s[cur + 2]) && s[cur + 3] == '-') {
                    return false;
                }
                if (is_ascii_alpha(s[cur])) {
                    std::string low_tail = ascii_lower(s.substr(cur, 4));
                    if (!(low_tail.rfind("rub", 0) == 0 || low_tail.rfind("rur", 0) == 0)) {
                        return false;
                    }
                }
            }

            out_kopecks = val * 100 + frac_kopecks;
            out_end = cur;
            return true;
        }

        inline bool has_nonprice_unit_after(const std::string& s, size_t pos) {
            size_t p = skip_spaces_fwd(s, pos);
            if (p >= s.size()) {
                return false;
            }
            if (s[p] == '/') {
                return false;
            }
            if (s[p] == '-') {
                p = skip_spaces_fwd(s, p + 1);
            }

            std::string tail = normalize_for_match(s.substr(p, std::min<size_t>(s.size() - p, 36)));
            static const char* kStopPrefixes[] = {
                "мин", "час", "сек", "дн", "дня", "дне", "нед", "мес", "год", "лет",
                "прием", "отзыв", "мм", "см", "мг", "мл", "кг", "шт", "ед",
                "этап", "имплант", "зуб", "бал", "гр", "раз", "день", "чел", "пациент",
                "об/мин", "об/м", "вт", "квт", "ватт", "л", "литр", "бар", "гц", "v", "w"};
            if (!tail.empty() && tail[0] == '%') {
                return true;
            }
            for (const char* st : kStopPrefixes) {
                if (tail.rfind(st, 0) == 0) {
                    return true;
                }
            }
            return false;
        }

        inline bool detect_prefix_keyword(const std::string& s, size_t num_pos, std::string& out_kw, size_t& out_kw_start) {
            size_t p = num_pos;
            while (p > 0 && is_ascii_space(s[p - 1])) {
                --p;
            }
            if (p > 0 && (s[p - 1] == ':' || s[p - 1] == '-')) {
                --p;
                while (p > 0 && is_ascii_space(s[p - 1])) {
                    --p;
                }
            }
            if (p >= 4) {
                std::string cand = normalize_for_match(s.substr(p - 4, 4));
                if ((cand == "от" || cand == "до") && is_boundary_before(s, p - 4)) {
                    out_kw = cand;
                    out_kw_start = p - 4;
                    return true;
                }
            }
            return false;
        }

        inline bool is_currency_token(const std::string& norm) {
            return norm == "\xE2\x82\xBD" || norm == "руб" || norm == "руб." ||
                   norm == "рублей" || norm == "рубля" || norm == "р" || norm == "р." ||
                   norm == "rub" || norm == "rur";
        }

        inline std::string clean_service_fragment(std::string s) {
            s = trim(s);
            while (!s.empty()) {
                size_t len = s.size();
                char c = s.back();
                if (c == '|' || c == ':' || c == '-' || c == ',' || c == ';' || c == ' ' || c == '*') {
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
            while (!s.empty()) {
                char c = s.front();
                if (c == '|' || c == ':' || c == '-' || c == ',' || c == ';' || c == ' ' || c == '*') {
                    s.erase(s.begin());
                    continue;
                }
                size_t dlen = 0;
                if (is_dash_at(s, 0, dlen)) {
                    s.erase(0, dlen);
                    continue;
                }
                break;
            }
            s = trim(s);

            if (s.size() >= 3 && s.rfind("\xE2\x82\xBD") == s.size() - 3) {
                s.erase(s.size() - 3);
                s = trim(s);
            }
            if (s.size() >= 3 && s.find("\xE2\x82\xBD") == 0) {
                s.erase(0, 3);
                s = trim(s);
            }

            std::string low = utf8_to_lower_ru(s);
            if (is_currency_token(normalize_for_match(low))) {
                return "";
            }

            for (const std::string& pat : {"руб.", "руб", "р."}) {
                if (low.size() >= pat.size() && low.rfind(pat) == low.size() - pat.size()) {
                    s.erase(s.size() - pat.size());
                    s = trim(s);
                    break;
                }
            }

            // Удаление рекламных приставок вроде "Скидка -20%! Всего"
            std::string norm = normalize_for_match(s);
            if (norm.rfind("скидка", 0) == 0 || norm.rfind("акция", 0) == 0 ||
                norm.rfind("всего", 0) == 0 || norm == "всего") {
                size_t ex = s.find_first_of("!.:;");
                if (ex != std::string::npos) {
                    s = trim(s.substr(ex + 1));
                    std::string n2 = normalize_for_match(s);
                    if (n2.rfind("всего", 0) == 0) {
                        size_t sp = s.find(' ');
                        s = (sp != std::string::npos) ? trim(s.substr(sp + 1)) : "";
                    }
                } else {
                    return "";
                }
            }

            norm = normalize_for_match(s);
            if (norm == "цена" || norm == "стоимость" || norm == "подробнее" ||
                norm == "записаться" || norm == "подробнее записаться" ||
                norm == "заказать" || norm == "выбрать" || norm == "вызвать мастера" ||
                norm == "заказать звонок" || norm == "оставить заявку" || norm == "купить" ||
                norm == "работа" || norm == "запчасти") {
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

        inline bool is_unit_only_suffix(const std::string& right_norm) {
            if (right_norm.empty() || utf8_char_count(right_norm) > 20) {
                return false;
            }
            if (right_norm[0] == '/' || right_norm.rfind("за ", 0) == 0 || right_norm.rfind("в ", 0) == 0) {
                return !extract_explicit_raw_unit(right_norm).empty();
            }
            return false;
        }

        inline bool is_standalone_price_segment(const std::string& seg, size_t match_start, size_t match_end, bool is_table_cell, bool has_price_attr) {
            if (has_price_attr) {
                return true;
            }

            std::string left = normalize_for_match(seg.substr(0, match_start));
            std::string right = normalize_for_match(seg.substr(match_end));

            for (const char* btn : {"записаться", "подробнее", "заказать", "выбрать", "вызвать мастера", "заказать звонок", "оставить заявку"}) {
                size_t p = right.find(btn);
                if (p != std::string::npos) {
                    right.erase(p, std::string(btn).size());
                }
            }
            right = trim(right);

            if (!right.empty() && !is_unit_only_suffix(right)) {
                return false;
            }
            if (left.empty() || left == "цена" || left == "стоимость" || left == "цена:") {
                return true;
            }
            if (is_table_cell && left.empty()) {
                return true;
            }
            return false;
        }

        inline bool segment_has_explicit_currency(const std::string& seg) {
            std::string norm = normalize_for_match(seg);
            if (norm.find("\xE2\x82\xBD") != std::string::npos) {
                return true;
            }
            for (size_t i = 0; i < seg.size(); ++i) {
                if (!is_ascii_digit(seg[i])) {
                    continue;
                }
                long long dummy_k = 0;
                size_t end_p = 0;
                bool sp = false;
                bool fr = false;
                if (parse_number_at(seg, norm, i, dummy_k, end_p, sp, fr)) {
                    size_t ce = 0;
                    if (check_currency_after(seg, end_p, ce)) {
                        return true;
                    }
                    i = end_p;
                }
            }
            return false;
        }

        inline bool is_missing_price_dash(const std::string& seg) {
            std::string t = trim(seg);
            if (t == "-" || t == "\xE2\x80\x93" || t == "\xE2\x80\x94" || t == "\xE2\x88\x92") {
                return true;
            }
            std::string norm = normalize_for_match(t);
            return norm == "нет цены" || norm == "н/д" || norm == "цена отсутствует" || norm == "не указана";
        }

        inline bool is_currency_only_cell(const std::string& seg) {
            std::string norm = normalize_for_match(seg);
            return is_currency_token(norm);
        }

        inline std::vector<std::string> split_by_pipe(const std::string& s) {
            std::vector<std::string> cells;
            size_t start = 0;
            while (start <= s.size()) {
                size_t p = s.find('|', start);
                if (p == std::string::npos) {
                    std::string cell = trim(s.substr(start));
                    if (!cell.empty()) {
                        cells.push_back(std::move(cell));
                    }
                    break;
                }
                std::string cell = trim(s.substr(start, p - start));
                if (!cell.empty()) {
                    cells.push_back(std::move(cell));
                }
                start = p + 1;
            }
            return cells;
        }

        inline bool detect_inline_surcharge(const std::string& seg, size_t pos, std::string& surcharge_text, size_t& surcharge_end) {
            size_t p = skip_spaces_fwd(seg, pos);
            if (p >= seg.size() || seg[p] != '+') {
                return false;
            }
            size_t q = skip_spaces_fwd(seg, p + 1);
            if (q >= seg.size()) {
                return false;
            }

            size_t end_s = q;
            bool had_digit = false;
            while (end_s < seg.size() && seg[end_s] != '|' && seg[end_s] != ';') {
                if (is_ascii_digit(seg[end_s])) {
                    had_digit = true;
                }
                ++end_s;
            }
            if (!had_digit) {
                return false;
            }

            surcharge_text = trim(seg.substr(p, end_s - p));
            surcharge_end = end_s;
            return true;
        }

        inline std::vector<RawPriceMatch> extract_from_segment(const std::string& seg, bool is_table_cell, bool has_price_attr, bool allow_bare_any_price, bool allow_missing_dash) {
            std::vector<RawPriceMatch> results;
            std::string norm = normalize_for_match(seg);
            if (seg.empty() || is_noise_price_line(norm)) {
                return results;
            }

            size_t last_consumed_end = 0;

            for (size_t i = 0; i < seg.size(); ++i) {
                if (!is_ascii_digit(seg[i])) {
                    continue;
                }

                long long n1_kop = 0;
                size_t n1_end = 0;
                bool had_sp1 = false;
                bool has_frac1 = false;
                if (!parse_number_at(seg, norm, i, n1_kop, n1_end, had_sp1, has_frac1)) {
                    continue;
                }

                std::string kw;
                size_t match_start = i;
                detect_prefix_keyword(seg, i, kw, match_start);
                size_t cur_prefix_pos = match_start;
                if (check_currency_prefix_before(seg, match_start, cur_prefix_pos)) {
                    match_start = cur_prefix_pos;
                }

                if (match_start < last_consumed_end) {
                    match_start = i;
                    kw.clear();
                }

                size_t after_n1 = n1_end;
                size_t cur1_end = n1_end;
                bool has_cur1 = check_currency_after(seg, n1_end, cur1_end);
                if (has_cur1) {
                    after_n1 = cur1_end;
                }

                bool is_range = false;
                long long n2_kop = 0;
                size_t match_num_end = has_cur1 ? cur1_end : n1_end;
                bool has_frac2 = false;

                size_t after_sep = skip_spaces_fwd(seg, after_n1);
                size_t sep_end = after_sep;
                size_t dlen = 0;
                bool has_range_sep = false;

                if (is_dash_at(seg, after_sep, dlen)) {
                    has_range_sep = true;
                    sep_end = skip_spaces_fwd(seg, after_sep + dlen);
                } else if (after_sep + 4 <= seg.size()) {
                    std::string maybe_do = normalize_for_match(seg.substr(after_sep, 4));
                    if (maybe_do == "до" && is_boundary_after(seg, after_sep + 4)) {
                        has_range_sep = true;
                        sep_end = skip_spaces_fwd(seg, after_sep + 4);
                    }
                }

                if (has_range_sep && sep_end < seg.size() && is_ascii_digit(seg[sep_end])) {
                    long long cand_n2 = 0;
                    size_t cand_n2_end = 0;
                    bool cand_sp2 = false;
                    bool cand_frac2 = false;
                    if (parse_number_at(seg, norm, sep_end, cand_n2, cand_n2_end, cand_sp2, cand_frac2, true) &&
                        cand_n2 >= n1_kop) {
                        is_range = true;
                        n2_kop = cand_n2;
                        match_num_end = cand_n2_end;
                        has_frac2 = cand_frac2;
                    }
                }

                size_t cur_end = match_num_end;
                bool has_cur2 = check_currency_after(seg, match_num_end, cur_end);
                bool has_currency = has_cur1 || has_cur2;
                if (match_start < i) {
                    has_currency = true;
                }

                if (!has_currency && has_nonprice_unit_after(seg, match_num_end)) {
                    i = match_num_end;
                    continue;
                }

                if (!has_currency) {
                    bool standalone = is_standalone_price_segment(
                        seg, match_start, cur_end, is_table_cell, has_price_attr || allow_bare_any_price);
                    if (!standalone) {
                        i = match_num_end;
                        continue;
                    }
                    if ((has_frac1 || has_frac2) && !(has_price_attr || allow_bare_any_price || is_table_cell)) {
                        i = match_num_end;
                        continue;
                    }

                    bool trusted_price_cell = has_price_attr || allow_bare_any_price;
                    long long min_kop = trusted_price_cell ? 0 : 10000;
                    if (n1_kop < min_kop || n1_kop > 1000000000LL) {
                        i = match_num_end;
                        continue;
                    }
                    if (!trusted_price_cell && !is_range && !has_frac1 && kw.empty() && !had_sp1 &&
                        n1_kop >= 199000 && n1_kop <= 203500) {
                        i = match_num_end;
                        continue;
                    }
                }

                if (is_range && !has_currency) {
                    bool trusted_price_cell = has_price_attr || allow_bare_any_price;
                    long long min_kop = trusted_price_cell ? 0 : 10000;
                    if (n2_kop < min_kop || n2_kop > 1000000000LL) {
                        i = match_num_end;
                        continue;
                    }
                }

                std::string surcharge_txt;
                size_t sur_end = cur_end;
                if (detect_inline_surcharge(seg, cur_end, surcharge_txt, sur_end)) {
                    cur_end = sur_end;
                }

                // Захват последующих оговорок вроде "(в случае отказа — 500 руб.)"
                std::string clause_cond_txt;
                size_t p_cond = skip_spaces_fwd(seg, cur_end);
                if (p_cond < seg.size() && (seg[p_cond] == '(' || starts_with_at(seg, p_cond, "при ") ||
                                            starts_with_at(seg, p_cond, "в случае "))) {
                    std::string norm_rem = normalize_for_match(seg.substr(p_cond));
                    if (norm_rem.find("отказ") != std::string::npos || norm_rem.find("согласи") != std::string::npos) {
                        size_t end_cond = seg.size();
                        if (seg[p_cond] == '(') {
                            size_t close_paren = seg.find(')', p_cond);
                            if (close_paren != std::string::npos) {
                                end_cond = close_paren + 1;
                            }
                        }
                        clause_cond_txt = trim(seg.substr(p_cond, end_cond - p_cond));
                        cur_end = end_cond;
                    }
                }

                std::string between_prev = seg.substr(last_consumed_end, match_start - last_consumed_end);
                std::string between_clean = clean_service_fragment(between_prev);

                if (!results.empty() && trim(between_prev).empty()) {
                    RawPriceMatch& prev = results.back();
                    prev.raw_price = trim(seg.substr(match_start, cur_end - match_start));
                    prev.trailing_context = trim(seg.substr(cur_end));
                    last_consumed_end = cur_end;
                    i = cur_end;
                    continue;
                }

                RawPriceMatch m;
                m.found = true;
                m.raw_price = trim(seg.substr(match_start, cur_end - match_start));
                m.inline_service = between_clean;
                m.trailing_context = trim(seg.substr(cur_end));
                if (!surcharge_txt.empty()) {
                    m.raw_conditions = extract_explicit_raw_conditions(surcharge_txt);
                }
                if (!clause_cond_txt.empty()) {
                    std::string extra_cond = extract_explicit_raw_conditions(clause_cond_txt);
                    if (!extra_cond.empty()) {
                        m.raw_conditions = m.raw_conditions.empty() ? extra_cond : (m.raw_conditions + "; " + extra_cond);
                    }
                }
                results.push_back(std::move(m));

                last_consumed_end = cur_end;
                i = cur_end;
            }

            if (!results.empty()) {
                for (size_t idx = 0; idx + 1 < results.size(); ++idx) {
                    std::string tail = results[idx].trailing_context;
                    size_t next_pos = tail.find(results[idx + 1].raw_price);
                    if (next_pos != std::string::npos) {
                        results[idx].trailing_context = trim(tail.substr(0, next_pos));
                    }
                }
                return results;
            }

            if (contains_word(norm, "бесплатно") &&
                norm.find("парковк") == std::string::npos &&
                norm.find("wi-fi") == std::string::npos &&
                utf8_char_count(seg) <= 130) {
                RawPriceMatch m;
                m.found = true;
                std::string low_seg = utf8_to_lower_ru(seg);
                size_t raw_pos = low_seg.find("бесплатно");
                if (raw_pos != std::string::npos) {
                    m.inline_service = clean_service_fragment(seg.substr(0, raw_pos));
                    m.raw_price = trim(seg.substr(raw_pos));
                    m.trailing_context = m.raw_price;
                } else {
                    m.raw_price = trim(seg);
                    m.trailing_context = trim(seg);
                }
                results.push_back(std::move(m));
                return results;
            }

            static const char* kNegotiable[] = {
                "по договоренности", "цена по запросу", "стоимость по запросу",
                "по запросу", "договорная", "по согласованию"};
            for (const char* pat : kNegotiable) {
                if (norm.find(pat) != std::string::npos && utf8_char_count(seg) <= 130) {
                    RawPriceMatch m;
                    m.found = true;
                    m.raw_price = trim(seg);
                    size_t pos = norm.find(pat);
                    if (pos > 0) {
                        m.inline_service = clean_service_fragment(seg.substr(0, std::min(pos, seg.size())));
                        m.raw_price = trim(seg.substr(std::min(pos, seg.size())));
                    }
                    m.trailing_context = m.raw_price;
                    results.push_back(std::move(m));
                    return results;
                }
            }
            if ((is_table_cell || has_price_attr || allow_bare_any_price) &&
                norm.find("уточняйте") != std::string::npos && utf8_char_count(seg) <= 80) {
                RawPriceMatch m;
                m.found = true;
                m.raw_price = trim(seg);
                m.trailing_context = m.raw_price;
                results.push_back(std::move(m));
                return results;
            }

            if (allow_missing_dash && is_missing_price_dash(seg)) {
                RawPriceMatch m;
                m.found = true;
                m.raw_price = trim(seg);
                results.push_back(std::move(m));
                return results;
            }

            return results;
        }

        inline bool match_unit_stem(const std::string& norm, const std::string& stem, bool allow_dot_after = true) {
            auto check_at = [&](size_t pos, size_t len) {
                if (pos + len > norm.size()) {
                    return false;
                }
                if (norm.compare(pos, len, stem) != 0) {
                    return false;
                }
                size_t after = pos + len;
                if (allow_dot_after && after < norm.size() && norm[after] == '.') {
                    return true;
                }
                return is_boundary_after(norm, after);
            };

            for (size_t p = 0; (p = norm.find('/', p)) != std::string::npos; ++p) {
                size_t q = skip_spaces_fwd(norm, p + 1);
                if (check_at(q, stem.size())) {
                    return true;
                }
            }

            std::string p1 = "за " + stem;
            std::string p2 = "за 1 " + stem;
            std::string p3 = "в " + stem;
            std::string p4 = "1 " + stem;
            for (const std::string& pat : {p1, p2, p3, p4}) {
                size_t pos = 0;
                while ((pos = norm.find(pat, pos)) != std::string::npos) {
                    if (is_boundary_before(norm, pos)) {
                        size_t after = pos + pat.size();
                        if ((allow_dot_after && after < norm.size() && norm[after] == '.') ||
                            is_boundary_after(norm, after)) {
                            return true;
                        }
                    }
                    ++pos;
                }
            }

            if (norm == stem || norm == (stem + ".")) {
                return true;
            }
            return false;
        }

    }  // namespace detail

    inline std::string extract_explicit_raw_unit(const std::string& text) {
        std::string norm = normalize_for_match(text);
        if (norm.empty()) {
            return "";
        }

        if (norm.find("1-3 зуб") != std::string::npos || norm.find("1–3 зуб") != std::string::npos) {
            return "1-3 зуба";
        }
        if (norm.find("две челюсти") != std::string::npos || norm.find("обе челюсти") != std::string::npos ||
            norm.find("2 челюст") != std::string::npos) {
            return "2 челюсти";
        }
        if (norm.find("1 челюст") != std::string::npos || norm.find("за челюст") != std::string::npos ||
            detail::match_unit_stem(norm, "челюсть")) {
            return "1 челюсть";
        }
        if (norm.find("полость рта") != std::string::npos || norm.find("полости рта") != std::string::npos) {
            return "полость рта";
        }
        if (detail::match_unit_stem(norm, "км")) {
            return "1 км";
        }
        if (detail::match_unit_stem(norm, "час") || detail::match_unit_stem(norm, "ч", true)) {
            return "1 час";
        }
        if (detail::match_unit_stem(norm, "шт")) {
            return "1 шт.";
        }
        if (detail::match_unit_stem(norm, "ед") || norm.find("за единицу") != std::string::npos) {
            return "1 ед.";
        }
        if (detail::match_unit_stem(norm, "зуб") || norm.find("одного зуба") != std::string::npos) {
            return "1 зуб";
        }
        if (detail::match_unit_stem(norm, "канал")) {
            return "1 канал";
        }
        if (detail::match_unit_stem(norm, "имплант")) {
            return "1 имплант";
        }
        if (detail::match_unit_stem(norm, "снимок") || norm.find("за снимок") != std::string::npos) {
            return "1 снимок";
        }
        if (detail::match_unit_stem(norm, "день") || detail::match_unit_stem(norm, "сутки") ||
            norm.find("в сутки") != std::string::npos) {
            return "1 день";
        }
        if (detail::match_unit_stem(norm, "визит") || detail::match_unit_stem(norm, "прием")) {
            return "1 приём";
        }
        if (detail::match_unit_stem(norm, "выезд")) {
            return "1 выезд";
        }
        if (norm.find("пог. м") != std::string::npos || norm.find("пог.м") != std::string::npos ||
            norm.find("м.п.") != std::string::npos || norm.find("погонный метр") != std::string::npos) {
            return "1 пог. м";
        }
        if (norm.find("м2") != std::string::npos || norm.find("м²") != std::string::npos ||
            norm.find("кв. м") != std::string::npos || norm.find("кв.м") != std::string::npos) {
            return "1 м²";
        }
        if (norm.find("за процедур") != std::string::npos || detail::match_unit_stem(norm, "процедура")) {
            return "1 процедура";
        }
        if (detail::match_unit_stem(norm, "сеанс")) {
            return "1 сеанс";
        }
        if (norm.find("за услуг") != std::string::npos || detail::match_unit_stem(norm, "услуга")) {
            return "1 услуга";
        }
        if (norm.find("за точк") != std::string::npos || detail::match_unit_stem(norm, "точка")) {
            return "1 точка";
        }
        return "";
    }

    inline std::string extract_explicit_raw_conditions(const std::string& text) {
        std::string norm = normalize_for_match(text);
        if (norm.empty()) {
            return "";
        }
        std::vector<std::string> conds;
        auto add_cond = [&](const std::string& c) {
            if (std::find(conds.begin(), conds.end(), c) == conds.end()) {
                conds.push_back(c);
            }
        };

        if (norm.find("под ключ") != std::string::npos || norm.find("все включено") != std::string::npos) {
            add_cond("под ключ");
        }

        if (norm.find("запчаст") != std::string::npos) {
            if (norm.find("отдельно") != std::string::npos || norm.find("без ") != std::string::npos ||
                norm.find("не входят") != std::string::npos) {
                add_cond("запчасти отдельно");
            } else if (norm.find("включ") != std::string::npos || norm.find("входят") != std::string::npos || norm.find("с запчаст") != std::string::npos) {
                add_cond("запчасти включены");
            }
        }
        if (norm.find("детал") != std::string::npos) {
            if (norm.find("отдельно") != std::string::npos || norm.find("без ") != std::string::npos ||
                norm.find("не входят") != std::string::npos) {
                add_cond("детали отдельно");
            } else if (norm.find("включ") != std::string::npos || norm.find("с детал") != std::string::npos) {
                add_cond("детали включены");
            }
        }
        if (norm.find("материал") != std::string::npos) {
            if (norm.find("отдельно") != std::string::npos || norm.find("без ") != std::string::npos ||
                norm.find("не входят") != std::string::npos) {
                add_cond("материалы отдельно");
            } else if (norm.find("включ") != std::string::npos || norm.find("с материал") != std::string::npos) {
                add_cond("материалы включены");
            }
        }
        if (norm.find("комплектующ") != std::string::npos && norm.find("отдельно") != std::string::npos) {
            add_cond("комплектующие отдельно");
        }

        if (norm.find("анестез") != std::string::npos) {
            add_cond("анестезия отдельно");
        }
        if (norm.find("коронк") != std::string::npos &&
            (norm.find("отдельно") != std::string::npos || norm.find("без коронк") != std::string::npos)) {
            add_cond("коронка отдельно");
        }
        if (norm.find("диагностик") != std::string::npos && norm.find("отдельно") != std::string::npos) {
            add_cond("диагностика отдельно");
        }
        if (norm.find("выезд") != std::string::npos) {
            if (norm.find("отдельно") != std::string::npos || norm.find("платн") != std::string::npos ||
                norm.find("+ выезд") != std::string::npos || norm.find("+выезд") != std::string::npos) {
                add_cond("выезд отдельно");
            } else if (norm.find("бесплатн") != std::string::npos || norm.find("включ") != std::string::npos) {
                add_cond("выезд бесплатный");
            }
        }
        if (norm.find("демонтаж") != std::string::npos) {
            if (norm.find("отдельно") != std::string::npos || norm.find("без ") != std::string::npos) {
                add_cond("демонтаж отдельно");
            } else if (norm.find("включ") != std::string::npos || norm.find("с демонтаж") != std::string::npos) {
                add_cond("демонтаж включён");
            }
        }
        if (norm.find("минимальный заказ") != std::string::npos || norm.find("мин. заказ") != std::string::npos) {
            add_cond("минимальный заказ");
        }

        if (norm.find("при отказе") != std::string::npos || norm.find("в случае отказа") != std::string::npos) {
            add_cond("при отказе от ремонта");
        } else if (norm.find("при согласии") != std::string::npos) {
            add_cond("при согласии на ремонт");
        } else if (norm.find("при ремонте") != std::string::npos) {
            add_cond("при ремонте");
        } else if (norm.find("при заказе") != std::string::npos) {
            add_cond("при заказе");
        } else if (norm.find("при лечении") != std::string::npos) {
            add_cond("при лечении");
        } else if (norm.find("при условии") != std::string::npos) {
            add_cond("при условии");
        }

        if (conds.empty()) {
            if (norm.find("оплачивается отдельно") != std::string::npos ||
                norm.find("оплачиваются отдельно") != std::string::npos) {
                add_cond("доплата отдельно");
            } else if (norm.find("доплата") != std::string::npos) {
                add_cond("возможна доплата");
            }
        }

        std::string joined;
        for (size_t i = 0; i < conds.size(); ++i) {
            if (i > 0) {
                joined += "; ";
            }
            joined += conds[i];
        }
        return joined;
    }

    inline std::vector<RawPriceMatch> extract_raw_prices_from_line(const HtmlLine& line) {
        std::vector<RawPriceMatch> out;
        if (line.text.empty()) {
            return out;
        }

        if (!line.is_table_row && line.text.find('|') == std::string::npos) {
            auto matches = detail::extract_from_segment(
                line.text, false, line.has_price_attr, line.has_price_attr, false);
            std::string shared_service;
            for (size_t i = 0; i < matches.size(); ++i) {
                if (i == 0) {
                    shared_service = matches[i].inline_service;
                } else if (matches[i].inline_service.empty() && !shared_service.empty()) {
                    matches[i].inline_service = shared_service;
                }
                if (matches[i].raw_unit.empty()) {
                    matches[i].raw_unit = extract_explicit_raw_unit(
                        matches[i].inline_service + " " + matches[i].trailing_context);
                }
                if (matches[i].raw_conditions.empty()) {
                    matches[i].raw_conditions = extract_explicit_raw_conditions(
                        matches[i].inline_service + " " + matches[i].trailing_context);
                }
            }
            return matches;
        }

        const std::vector<std::string> cells = !line.cells.empty()
                                                   ? line.cells
                                                   : detail::split_by_pipe(line.text);

        if (cells.size() <= 1) {
            TableColRole role = (!line.cell_roles.empty()) ? line.cell_roles[0] : TableColRole::kUnknown;
            if (role == TableColRole::kNonPrice) {
                return out;
            }
            bool trusted = line.has_price_attr || (role == TableColRole::kPrice);
            auto matches = detail::extract_from_segment(
                line.text, line.is_table_row, line.has_price_attr, trusted, trusted);
            for (auto& m : matches) {
                if (m.raw_unit.empty()) {
                    m.raw_unit = extract_explicit_raw_unit(m.inline_service + " " + m.trailing_context);
                }
                if (m.raw_conditions.empty()) {
                    m.raw_conditions = extract_explicit_raw_conditions(
                        m.inline_service + " " + m.trailing_context);
                }
            }
            return matches;
        }

        bool row_has_currency = false;
        bool has_explicit_price_col = false;
        for (size_t c = 0; c < cells.size(); ++c) {
            TableColRole role = (c < line.cell_roles.size()) ? line.cell_roles[c] : TableColRole::kUnknown;
            if (role == TableColRole::kPrice) {
                has_explicit_price_col = true;
            }
            if (role != TableColRole::kNonPrice && detail::segment_has_explicit_currency(cells[c])) {
                row_has_currency = true;
            }
        }

        std::string base_service;
        for (size_t c = 0; c < cells.size(); ++c) {
            TableColRole role = (c < line.cell_roles.size()) ? line.cell_roles[c] : TableColRole::kUnknown;
            if (role == TableColRole::kService) {
                std::string cleaned = detail::clean_service_fragment(cells[c]);
                if (!cleaned.empty()) {
                    base_service = base_service.empty() ? cleaned : (base_service + " — " + cleaned);
                }
            }
        }
        if (base_service.empty()) {
            for (size_t c = 0; c < cells.size(); ++c) {
                TableColRole role = (c < line.cell_roles.size()) ? line.cell_roles[c] : TableColRole::kUnknown;
                if (role == TableColRole::kNonPrice || role == TableColRole::kPrice ||
                    role == TableColRole::kUnit || role == TableColRole::kConditions) {
                    continue;
                }
                std::string cleaned = detail::clean_service_fragment(cells[c]);
                if (!cleaned.empty() && has_letters(cleaned) &&
                    !detail::segment_has_explicit_currency(cells[c])) {
                    base_service = cleaned;
                    break;
                }
            }
        }

        std::string row_extra_cond;

        for (size_t c = 0; c < cells.size(); ++c) {
            TableColRole role = (c < line.cell_roles.size()) ? line.cell_roles[c] : TableColRole::kUnknown;
            bool cell_price_attr = (c < line.cell_has_price_attr.size())
                                       ? line.cell_has_price_attr[c]
                                       : line.has_price_attr;

            if (role == TableColRole::kNonPrice || role == TableColRole::kService) {
                continue;
            }

            if (role == TableColRole::kUnit) {
                std::string unit_hit = extract_explicit_raw_unit(cells[c]);
                if (unit_hit.empty()) {
                    unit_hit = trim(cells[c]);
                }
                if (!out.empty() && out.back().raw_unit.empty() && !detail::is_missing_price_dash(unit_hit)) {
                    out.back().raw_unit = unit_hit;
                }
                continue;
            }

            if (role == TableColRole::kConditions) {
                std::string cond_hit = extract_explicit_raw_conditions(cells[c]);
                if (cond_hit.empty() && !detail::is_missing_price_dash(cells[c])) {
                    cond_hit = trim(cells[c]);
                }
                if (!cond_hit.empty()) {
                    if (!out.empty() && out.back().raw_conditions.empty()) {
                        out.back().raw_conditions = cond_hit;
                    } else {
                        row_extra_cond = row_extra_cond.empty() ? cond_hit : (row_extra_cond + "; " + cond_hit);
                    }
                }
                continue;
            }

            if (detail::is_currency_only_cell(cells[c])) {
                if (!out.empty() && out.back().raw_price.find(cells[c]) == std::string::npos) {
                    out.back().raw_price += " " + trim(cells[c]);
                }
                continue;
            }

            bool cell_has_curr = detail::segment_has_explicit_currency(cells[c]);
            bool allow_bare = (role == TableColRole::kPrice) || cell_price_attr ||
                              (!has_explicit_price_col && !row_has_currency && !base_service.empty());
            bool allow_dash = (role == TableColRole::kPrice) || cell_price_attr ||
                              (!has_explicit_price_col && !base_service.empty());

            if (row_has_currency && !cell_has_curr && role != TableColRole::kPrice && !cell_price_attr) {
                allow_bare = false;
            }

            auto cell_matches = detail::extract_from_segment(
                cells[c], true, cell_price_attr, allow_bare, allow_dash);

            if (row_has_currency && !cell_has_curr && role != TableColRole::kPrice && !cell_price_attr) {
                cell_matches.erase(
                    std::remove_if(cell_matches.begin(), cell_matches.end(), [](const RawPriceMatch& m) {
                        return !detail::segment_has_explicit_currency(m.raw_price) &&
                               normalize_for_match(m.raw_price).find("бесплатно") == std::string::npos &&
                               normalize_for_match(m.raw_price).find("по запросу") == std::string::npos &&
                               normalize_for_match(m.raw_price).find("договор") == std::string::npos;
                    }),
                    cell_matches.end());
            }

            if (cell_matches.empty()) {
                std::string unit_hit = extract_explicit_raw_unit(cells[c]);
                std::string cond_hit = extract_explicit_raw_conditions(cells[c]);

                if (!out.empty() && (!unit_hit.empty() || !cond_hit.empty()) &&
                    utf8_char_count(cells[c]) <= 60) {
                    RawPriceMatch& prev = out.back();
                    if (!unit_hit.empty() && prev.raw_unit.empty()) {
                        prev.raw_unit = unit_hit;
                    }
                    if (!cond_hit.empty()) {
                        prev.raw_conditions = prev.raw_conditions.empty()
                                                  ? cond_hit
                                                  : (prev.raw_conditions + "; " + cond_hit);
                    }
                    continue;
                }
                continue;
            }

            for (auto& m : cell_matches) {
                std::string full_service = base_service;
                if (!m.inline_service.empty() && m.inline_service != base_service) {
                    full_service = full_service.empty()
                                       ? m.inline_service
                                       : (full_service + " — " + m.inline_service);
                }
                m.inline_service = full_service;
                if (m.raw_unit.empty()) {
                    m.raw_unit = extract_explicit_raw_unit(m.inline_service + " " + m.trailing_context);
                }
                if (m.raw_conditions.empty()) {
                    m.raw_conditions = extract_explicit_raw_conditions(
                        m.inline_service + " " + m.trailing_context);
                }
                if (!row_extra_cond.empty()) {
                    m.raw_conditions = m.raw_conditions.empty()
                                           ? row_extra_cond
                                           : (m.raw_conditions + "; " + row_extra_cond);
                }
                out.push_back(std::move(m));
            }
        }

        return out;
    }

}  // namespace prices::parser_detail