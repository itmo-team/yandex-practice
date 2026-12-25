#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>

namespace prices::parser_detail {

    inline bool is_ascii_space(char c) {
        return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v';
    }

    inline bool is_ascii_digit(char c) {
        return c >= '0' && c <= '9';
    }

    inline bool is_ascii_alpha(char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    }

    inline bool is_ascii_alnum(char c) {
        return is_ascii_alpha(c) || is_ascii_digit(c);
    }

    inline std::string trim(const std::string& s) {
        size_t l = 0;
        while (l < s.size() && is_ascii_space(s[l])) {
            ++l;
        }
        size_t r = s.size();
        while (r > l && is_ascii_space(s[r - 1])) {
            --r;
        }
        return s.substr(l, r - l);
    }

    inline std::string collapse_spaces(const std::string& s) {
        std::string out;
        out.reserve(s.size());
        bool prev_space = true;
        for (char c : s) {
            if (is_ascii_space(c)) {
                if (!prev_space) {
                    out.push_back(' ');
                    prev_space = true;
                }
            } else {
                out.push_back(c);
                prev_space = false;
            }
        }
        if (!out.empty() && out.back() == ' ') {
            out.pop_back();
        }
        return out;
    }

    inline std::string ascii_lower(std::string_view s) {
        std::string out(s);
        for (char& c : out) {
            if (c >= 'A' && c <= 'Z') {
                c = static_cast<char>(c - 'A' + 'a');
            }
        }
        return out;
    }

    inline void append_utf8(std::string& out, uint32_t cp) {
        if (cp <= 0x7F) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FF) {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0xFFFF) {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0x10FFFF) {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }

    inline bool looks_like_win1251(std::string_view html) {
        std::string head = ascii_lower(html.substr(0, std::min<size_t>(html.size(), 4096)));
        return head.find("windows-1251") != std::string::npos ||
               head.find("cp1251") != std::string::npos;
    }

    inline std::string win1251_to_utf8(std::string_view s) {
        std::string out;
        out.reserve(s.size() * 2);
        for (unsigned char b : s) {
            if (b < 0x80) {
                out.push_back(static_cast<char>(b));
            } else if (b >= 0xC0 && b <= 0xDF) {
                append_utf8(out, 0x0410u + (b - 0xC0u));
            } else if (b >= 0xE0) {
                append_utf8(out, 0x0430u + (b - 0xE0u));
            } else {
                switch (b) {
                    case 0xA8:
                        append_utf8(out, 0x0401);
                        break;
                    case 0xB8:
                        append_utf8(out, 0x0451);
                        break;
                    case 0xB9:
                        append_utf8(out, 0x2116);
                        break;
                    case 0x96:
                        append_utf8(out, 0x2013);
                        break;
                    case 0x97:
                        append_utf8(out, 0x2014);
                        break;
                    case 0xAB:
                        append_utf8(out, 0x00AB);
                        break;
                    case 0xBB:
                        append_utf8(out, 0x00BB);
                        break;
                    case 0xA0:
                        out.push_back(' ');
                        break;
                    case 0x85:
                        append_utf8(out, 0x2026);
                        break;
                    case 0x93:
                    case 0x94:
                    case 0x84:
                        out.push_back('"');
                        break;
                    case 0x91:
                    case 0x92:
                        out.push_back('\'');
                        break;
                    case 0x95:
                        append_utf8(out, 0x2022);
                        break;
                    case 0xA9:
                        append_utf8(out, 0x00A9);
                        break;
                    case 0xAE:
                        append_utf8(out, 0x00AE);
                        break;
                    case 0xB0:
                        append_utf8(out, 0x00B0);
                        break;
                    default:
                        out.push_back(' ');
                        break;
                }
            }
        }
        return out;
    }

    inline std::string ensure_utf8(std::string_view html) {
        if (looks_like_win1251(html)) {
            return win1251_to_utf8(html);
        }
        return std::string(html);
    }

    inline std::string utf8_to_lower_ru(const std::string& s) {
        std::string out;
        out.reserve(s.size());
        for (size_t i = 0; i < s.size();) {
            unsigned char b0 = static_cast<unsigned char>(s[i]);
            if (b0 < 0x80) {
                out.push_back(
                    (b0 >= 'A' && b0 <= 'Z') ? static_cast<char>(b0 - 'A' + 'a') : static_cast<char>(b0));
                ++i;
            } else if (i + 1 < s.size() && (b0 == 0xD0 || b0 == 0xD1)) {
                unsigned char b1 = static_cast<unsigned char>(s[i + 1]);
                if (b0 == 0xD0 && b1 >= 0x90 && b1 <= 0x9F) {
                    out.push_back(static_cast<char>(0xD0));
                    out.push_back(static_cast<char>(b1 + 0x20));
                } else if (b0 == 0xD0 && b1 >= 0xA0 && b1 <= 0xAF) {
                    out.push_back(static_cast<char>(0xD1));
                    out.push_back(static_cast<char>(b1 - 0x20));
                } else if (b0 == 0xD0 && b1 == 0x81) {
                    out.push_back(static_cast<char>(0xD1));
                    out.push_back(static_cast<char>(0x91));
                } else {
                    out.push_back(static_cast<char>(b0));
                    out.push_back(static_cast<char>(b1));
                }
                i += 2;
            } else {
                out.push_back(static_cast<char>(b0));
                ++i;
            }
        }
        return out;
    }

    inline std::string normalize_for_match(const std::string& s) {
        std::string low = utf8_to_lower_ru(s);
        std::string out;
        out.reserve(low.size());
        for (size_t i = 0; i < low.size();) {
            unsigned char b0 = static_cast<unsigned char>(low[i]);
            if (i + 1 < low.size() && b0 == 0xD1 && static_cast<unsigned char>(low[i + 1]) == 0x91) {
                out.push_back(static_cast<char>(0xD0));
                out.push_back(static_cast<char>(0xB5));
                i += 2;
            } else {
                out.push_back(low[i]);
                ++i;
            }
        }
        return collapse_spaces(out);
    }

    inline bool parse_uint_dec(const std::string& s, uint32_t& out) {
        if (s.empty() || s.size() > 8) {
            return false;
        }
        uint32_t val = 0;
        for (char c : s) {
            if (!is_ascii_digit(c)) {
                return false;
            }
            val = val * 10 + static_cast<uint32_t>(c - '0');
        }
        out = val;
        return true;
    }

    inline bool parse_uint_hex(const std::string& s, uint32_t& out) {
        if (s.empty() || s.size() > 6) {
            return false;
        }
        uint32_t val = 0;
        for (char c : s) {
            val *= 16;
            if (c >= '0' && c <= '9') {
                val += static_cast<uint32_t>(c - '0');
            } else if (c >= 'a' && c <= 'f') {
                val += static_cast<uint32_t>(c - 'a' + 10);
            } else if (c >= 'A' && c <= 'F') {
                val += static_cast<uint32_t>(c - 'A' + 10);
            } else {
                return false;
            }
        }
        out = val;
        return true;
    }

    inline std::string decode_html_entities(const std::string& s) {
        std::string out;
        out.reserve(s.size());

        for (size_t i = 0; i < s.size();) {
            unsigned char b0 = static_cast<unsigned char>(s[i]);

            if (b0 == 0xC2 && i + 1 < s.size() && static_cast<unsigned char>(s[i + 1]) == 0xA0) {
                out.push_back(' ');
                i += 2;
                continue;
            }
            if (b0 == 0xE2 && i + 2 < s.size() && static_cast<unsigned char>(s[i + 1]) == 0x80) {
                unsigned char b2 = static_cast<unsigned char>(s[i + 2]);
                if (b2 == 0x82 || b2 == 0x83 || b2 == 0x89 || b2 == 0xAF) {
                    out.push_back(' ');
                    i += 3;
                    continue;
                }
            }

            if (s[i] == '&') {
                size_t semi = s.find(';', i + 1);
                if (semi != std::string::npos && semi - i <= 12) {
                    std::string ent = s.substr(i + 1, semi - i - 1);
                    std::string low = ascii_lower(ent);

                    if (low == "nbsp" || low == "thinsp" || low == "ensp" || low == "emsp") {
                        out.push_back(' ');
                        i = semi + 1;
                        continue;
                    }
                    if (low == "ndash" || low == "mdash" || low == "minus") {
                        out.push_back('-');
                        i = semi + 1;
                        continue;
                    }
                    if (low == "amp") {
                        out.push_back('&');
                        i = semi + 1;
                        continue;
                    }
                    if (low == "lt") {
                        out.push_back('<');
                        i = semi + 1;
                        continue;
                    }
                    if (low == "gt") {
                        out.push_back('>');
                        i = semi + 1;
                        continue;
                    }
                    if (low == "quot" || low == "laquo" || low == "raquo" ||
                        low == "bdquo" || low == "ldquo" || low == "rdquo") {
                        out.push_back('"');
                        i = semi + 1;
                        continue;
                    }
                    if (low == "apos") {
                        out.push_back('\'');
                        i = semi + 1;
                        continue;
                    }
                    if (low == "ruble") {
                        out += "\xE2\x82\xBD";
                        i = semi + 1;
                        continue;
                    }
                    if (low == "copy") {
                        out += "(c)";
                        i = semi + 1;
                        continue;
                    }

                    if (!ent.empty() && ent[0] == '#') {
                        uint32_t cp = 0;
                        bool ok = false;
                        if (ent.size() >= 2 && (ent[1] == 'x' || ent[1] == 'X')) {
                            ok = parse_uint_hex(ent.substr(2), cp);
                        } else {
                            ok = parse_uint_dec(ent.substr(1), cp);
                        }
                        if (ok && cp > 0) {
                            if (cp == 0xA0 || cp == 0x2002 || cp == 0x2003 ||
                                cp == 0x2009 || cp == 0x202F) {
                                out.push_back(' ');
                            } else if (cp == 0x2013 || cp == 0x2014 || cp == 0x2212) {
                                out.push_back('-');
                            } else {
                                append_utf8(out, cp);
                            }
                            i = semi + 1;
                            continue;
                        }
                    }
                }
            }

            out.push_back(s[i]);
            ++i;
        }

        return out;
    }

    inline bool is_boundary_before(const std::string& s, size_t pos) {
        if (pos == 0) {
            return true;
        }
        unsigned char prev = static_cast<unsigned char>(s[pos - 1]);
        if (prev < 0x80) {
            return !(is_ascii_alnum(prev) || prev == '_');
        }
        if (pos >= 2) {
            unsigned char b0 = static_cast<unsigned char>(s[pos - 2]);
            if (b0 == 0xD0 || b0 == 0xD1) {
                return false;
            }
        }
        return true;
    }

    inline bool is_boundary_after(const std::string& s, size_t pos) {
        if (pos >= s.size()) {
            return true;
        }
        unsigned char cur = static_cast<unsigned char>(s[pos]);
        if (cur < 0x80) {
            return !(is_ascii_alnum(cur) || cur == '_');
        }
        if (pos + 1 < s.size() && (cur == 0xD0 || cur == 0xD1)) {
            return false;
        }
        return true;
    }

    inline bool contains_word(const std::string& norm_haystack, const std::string& word) {
        size_t pos = 0;
        while ((pos = norm_haystack.find(word, pos)) != std::string::npos) {
            if (is_boundary_before(norm_haystack, pos) &&
                is_boundary_after(norm_haystack, pos + word.size())) {
                return true;
            }
            pos += 1;
        }
        return false;
    }

    inline bool has_cyrillic(const std::string& s) {
        for (size_t i = 0; i + 1 < s.size(); ++i) {
            unsigned char b0 = static_cast<unsigned char>(s[i]);
            if (b0 == 0xD0 || b0 == 0xD1) {
                return true;
            }
        }
        return false;
    }

    inline bool has_letters(const std::string& s) {
        for (size_t i = 0; i < s.size(); ++i) {
            unsigned char b = static_cast<unsigned char>(s[i]);
            if (is_ascii_alpha(static_cast<char>(b))) {
                return true;
            }
            if (i + 1 < s.size() && (b == 0xD0 || b == 0xD1)) {
                return true;
            }
        }
        return false;
    }

    inline size_t utf8_char_count(const std::string& s) {
        size_t cnt = 0;
        for (unsigned char c : s) {
            if ((c & 0xC0) != 0x80) {
                ++cnt;
            }
        }
        return cnt;
    }

}  // namespace prices::parser_detail