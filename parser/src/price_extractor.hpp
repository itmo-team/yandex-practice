#pragma once

#include "html_parser.hpp"
#include "text_utils.hpp"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace price_extractor {

struct PriceMatch {
    bool found = false;
    std::string raw_price;       // Исходная цена (как в HTML)
    std::string price_type;      // точная | от | до | диапазон | ноль при условии | по договорённости | цена отсутствует
    std::string min_val;         // Число мин (или пусто)
    std::string max_val;         // Число макс (или пусто)
    std::string inline_service;  // Текст услуги на той же строке до цены
    std::string trailing_context;// Текст на той же строке после цены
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
    // UTF-8: – (E2 80 93), — (E2 80 94), − (E2 88 92)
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
    if (left.find("№") != std::string::npos || left.find("©") != std::string::npos ||
        left.find("ст.") != std::string::npos || left.find("инн") != std::string::npos ||
        left.find("огрн") != std::string::npos || left.find("тел.") != std::string::npos ||
        left.find("all-on-") != std::string::npos || left.find("zoom") != std::string::npos) {
        return true;
    }
    return false;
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

    // Отсекаем время (09:00), даты (28.01.2026), дробные мм (0,3), оценки (5.0 / 69), телефоны (605-77-35)
    if (cur < s.size()) {
        if (s[cur] == ':') return false;
        if (s[cur] == '.' || s[cur] == ',') {
            if (cur + 2 < s.size() && s[cur + 1] == '0' && s[cur + 2] == '0' &&
                (cur + 3 >= s.size() || (!text_utils::is_ascii_digit(s[cur + 3]) && s[cur + 3] != '.'))) {
                cur += 3; // .00 или ,00 копейки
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
            if (!(low_tail.rfind("rub", 0) == 0 || low_tail.rfind("rur", 0) == 0)) {
                return false; // 3D, 12px, 64c8e
            }
        }
    }

    out_val = val;
    out_end = cur;
    return true;
}

inline bool check_currency_after(const std::string& s, size_t pos, size_t& end_pos) {
    size_t p = skip_spaces_fwd(s, pos);
    if (p >= s.size()) return false;

    // ₽ (E2 82 BD)
    if (starts_with_at(s, p, "\xE2\x82\xBD")) {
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

    // "р." или "р" на границе слова
    if (tail.rfind("р.", 0) == 0) {
        end_pos = p + 3; // "р" (2 байта) + "." (1 байт)
        return true;
    }
    if (tail.rfind("р", 0) == 0) {
        if (tail.size() == 2 || tail[2] == ' ' || tail[2] == '/' || tail[2] == ',') {
            end_pos = p + 2;
            return true;
        }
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

// Ищет "от" или "до" непосредственно перед позицией числа
inline bool detect_prefix_keyword(const std::string& s,
                                  size_t num_pos,
                                  std::string& out_kw,
                                  size_t& out_kw_start) {
    size_t p = num_pos;
    while (p > 0 && text_utils::is_ascii_space(s[p - 1])) --p;

    // "от" в UTF-8: D0 BE D1 82 (4 байта), "От": D0 9E D1 82
    // "до" в UTF-8: D0 B4 D0 BE (4 байта)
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
    // Убираем хвостовые разделители и слова "цена", "стоимость"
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
    if (norm.find("гк рф") != std::string::npos || norm.find("публичной офертой") != std::string::npos) {
        return true;
    }
    if (norm.rfind("©", 0) == 0 || norm.rfind("обновлено:", 0) == 0) {
        return true;
    }
    return false;
}

inline bool is_standalone_price_segment(const std::string& full_line,
                                        size_t match_start,
                                        size_t match_end,
                                        bool is_table_row,
                                        bool has_price_attr) {
    if (has_price_attr) return true;

    std::string left = text_utils::normalize_for_match(full_line.substr(0, match_start));
    std::string right = text_utils::normalize_for_match(full_line.substr(match_end));

    // Очищаем правый хвост от кнопок вроде "записаться", "подробнее"
    auto strip_btn = [](std::string r) {
        for (const char* btn : { "записаться", "подробнее", "заказать", "выбрать" }) {
            size_t p = r.find(btn);
            if (p != std::string::npos) {
                r.erase(p, std::string(btn).size());
            }
        }
        return text_utils::trim(r);
    };
    right = strip_btn(right);

    if (!right.empty()) return false;
    if (left.empty() || left == "цена" || left == "стоимость" || left == "цена:") return true;

    if (is_table_row) {
        // Если число стоит после '|' и до конца строки больше ничего нет
        size_t pipe = full_line.rfind('|', match_start);
        if (pipe != std::string::npos) {
            std::string after_pipe = text_utils::trim(full_line.substr(pipe + 1, match_start - pipe - 1));
            if (after_pipe.empty()) return true;
        }
    }
    return false;
}

} // namespace detail

inline PriceMatch extract_price_from_line(const html_parser::HtmlLine& line) {
    PriceMatch best;
    const std::string& s = line.text;
    std::string norm = text_utils::normalize_for_match(s);
    if (s.empty() || detail::is_noise_price_line(norm)) return best;

    // 1. Поиск числовых цен (с приоритетом вариантов с символом валюты)
    int best_score = -1;

    for (size_t i = 0; i < s.size(); ++i) {
        if (!text_utils::is_ascii_digit(s[i])) continue;

        long long n1 = 0;
        size_t n1_end = 0;
        bool had_sp1 = false;
        if (!detail::parse_number_at(s, norm, i, n1, n1_end, had_sp1)) continue;

        std::string kw;
        size_t match_start = i;
        if (detail::detect_prefix_keyword(s, i, kw, match_start)) {
            // kw = "от" или "до"
        }

        // Проверяем диапазон: "X - Y" или "от X до Y"
        bool is_range = false;
        long long n2 = 0;
        size_t match_num_end = n1_end;
        bool had_sp2 = false;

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
                had_sp2 = cand_sp2;
            }
        }

        size_t cur_end = match_num_end;
        bool has_currency = detail::check_currency_after(s, match_num_end, cur_end);

        if (!has_currency && detail::has_nonprice_unit_after(s, match_num_end)) {
            i = match_num_end;
            continue;
        }

        // Проверяем, что число без валюты — действительно цена, а не год или случайное число в тексте
        if (!has_currency) {
            bool standalone = detail::is_standalone_price_segment(
                s, match_start, cur_end, line.is_table_row, line.has_price_attr
            );
            if (!standalone) {
                i = match_num_end;
                continue;
            }
            if (n1 < 100 || n1 > 10000000) {
                i = match_num_end;
                continue;
            }
            // Отсекаем одиночный год (2020..2030) без разделителя тысяч и без "от/до/диапазона"
            if (!is_range && kw.empty() && !had_sp1 && n1 >= 1990 && n1 <= 2035) {
                i = match_num_end;
                continue;
            }
        }

        // Для диапазона без валюты проверяем второе число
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

            if (n1 == 0 && !is_range && has_currency) {
                best.price_type = "ноль при условии";
                best.min_val = "0";
                best.max_val = "0";
            } else if (is_range) {
                best.price_type = "диапазон";
                best.min_val = std::to_string(n1);
                best.max_val = std::to_string(n2);
            } else if (kw == "от") {
                best.price_type = "от";
                best.min_val = std::to_string(n1);
                best.max_val = "";
            } else if (kw == "до") {
                best.price_type = "до";
                best.min_val = "";
                best.max_val = std::to_string(n1);
            } else {
                best.price_type = "точная";
                best.min_val = std::to_string(n1);
                best.max_val = std::to_string(n1);
            }
        }

        i = cur_end;
    }

    if (best.found) return best;

    // 2. "ноль при условии" (текстовое "бесплатно")
    if (text_utils::contains_word(norm, "бесплатно") &&
        norm.find("парковк") == std::string::npos &&
        norm.find("wi-fi") == std::string::npos &&
        text_utils::utf8_char_count(s) <= 130) {
        size_t pos = norm.find("бесплатно");
        bool valid_free = line.is_table_row || line.has_price_attr ||
                          norm.find("при ") != std::string::npos ||
                          norm == "бесплатно" ||
                          s.find('|') != std::string::npos;
        if (valid_free) {
            best.found = true;
            best.price_type = "ноль при условии";
            best.raw_price = "бесплатно";
            best.min_val = "0";
            best.max_val = "0";
            size_t pipe = s.rfind('|');
            if (pipe != std::string::npos) {
                best.inline_service = detail::clean_inline_service(s.substr(0, pipe));
                best.raw_price = text_utils::trim(s.substr(pipe + 1));
            } else if (pos > 0) {
                best.inline_service = detail::clean_inline_service(s.substr(0, std::min(pos, s.size())));
            }
            return best;
        }
    }

    // 3. "по договорённости"
    static const char* kNegotiable[] = {
        "по договоренности", "цена по запросу", "стоимость по запросу",
        "договорная"
    };
    for (const char* pat : kNegotiable) {
        if (norm.find(pat) != std::string::npos && text_utils::utf8_char_count(s) <= 130) {
            best.found = true;
            best.price_type = "по договорённости";
            best.raw_price = pat;
            best.min_val = "";
            best.max_val = "";
            size_t pipe = s.rfind('|');
            if (pipe != std::string::npos) {
                best.inline_service = detail::clean_inline_service(s.substr(0, pipe));
                best.raw_price = text_utils::trim(s.substr(pipe + 1));
            }
            return best;
        }
    }

    return best;
}

} // namespace price_extractor