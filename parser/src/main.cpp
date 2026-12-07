#include "html_parser.hpp"
#include "normalizer.hpp"
#include "price_extractor.hpp"
#include "text_utils.hpp"

#include <algorithm>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <unordered_set>
#include <vector>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#endif

namespace fs = std::filesystem;

struct OutputRow {
    std::string company;
    std::string operation;
    std::string raw_price;
    std::string price_type;
    std::string min_val;
    std::string max_val;
    std::string unit;
    std::string conditions;
    std::string source;
    std::string date_collected;
    std::string notes;
};

static std::string current_date_ddmmyyyy() {
    std::time_t now = std::time(nullptr);
    std::tm tm_buf{};
#ifdef _MSC_VER
    localtime_s(&tm_buf, &now);
#else
    std::tm* tmp = std::localtime(&now);
    if (tmp) tm_buf = *tmp;
#endif
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%02d.%02d.%04d",
                  tm_buf.tm_mday, tm_buf.tm_mon + 1, tm_buf.tm_year + 1900);
    return std::string(buf);
}

static std::string read_file_binary(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    if (!in) return "";
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

static std::string csv_escape(const std::string& field) {
    bool need_quotes = false;
    for (char c : field) {
        if (c == ',' || c == '"' || c == '\n' || c == '\r') {
            need_quotes = true;
            break;
        }
    }
    if (!need_quotes) return field;
    std::string out = "\"";
    for (char c : field) {
        if (c == '"') out += "\"\"";
        else out.push_back(c);
    }
    out.push_back('"');
    return out;
}

static bool is_skip_title_candidate(const std::string& line_text) {
    std::string norm = text_utils::normalize_for_match(line_text);
    if (norm.empty()) return true;

    // Кнопки, служебные заголовки, разделители
    static const char* kExactNoise[] = {
        "-", "—", "подробнее", "записаться", "запись на прием", "подробнее записаться",
        "узнать подробнее", "заказать", "выбрать", "стоимость", "цены", "прайс",
        "прайс-лист", "услуги", "наши цены", "другие услуги", "назад", "на главную"
    };
    for (const char* w : kExactNoise) {
        if (norm == w) return true;
    }

    // Длительность / приёмы / даты
    if (norm.rfind("обновлено:", 0) == 0) return true;
    if (text_utils::utf8_char_count(norm) <= 35 &&
        (norm.find(" мин") != std::string::npos || norm.find(" час") != std::string::npos ||
         norm.find(" прием") != std::string::npos)) {
        return true;
    }

    // Имена фотофайлов и alt-подписи вроде 20240414_0101_DentaPlan_@alenyaskaphoto или FC0A2130_1
    if (line_text.find('_') != std::string::npos || line_text.find('@') != std::string::npos) {
        return true;
    }

    // Только цифры / номера шагов (1, 2, 3)
    if (!text_utils::has_letters(line_text)) return true;

    // Без кириллицы и похоже на технический ID (например HE5A7995)
    if (!text_utils::has_cyrillic(line_text) && text_utils::utf8_char_count(line_text) <= 20) {
        bool has_digits = false;
        for (char c : line_text) {
            if (text_utils::is_ascii_digit(c)) { has_digits = true; break; }
        }
        if (has_digits) return true;
    }

    // Длинные абзацы описания или предложения с точкой в конце
    size_t len = text_utils::utf8_char_count(line_text);
    if (len > 110) return true;
    if (len > 35 && (line_text.back() == '.' || line_text.back() == '!' || line_text.back() == '?')) {
        return true;
    }

    return false;
}

static std::string find_service_title_backward(const std::vector<html_parser::HtmlLine>& lines,
                                               const std::vector<price_extractor::PriceMatch>& matches,
                                               size_t cur_idx,
                                               const std::string& fallback_h1) {
    size_t min_idx = (cur_idx > 12) ? cur_idx - 12 : 0;
    for (size_t k = cur_idx; k > min_idx;) {
        --k;
        // Если встретили предыдущую цену — вышли за границы карточки текущей услуги
        if (matches[k].found) break;

        if (is_skip_title_candidate(lines[k].text)) continue;
        return lines[k].text;
    }
    return fallback_h1;
}

static std::vector<OutputRow> process_html_file(const fs::path& file_path,
                                                const std::string& date_str,
                                                bool known_only) {
    std::vector<OutputRow> rows;
    std::string html = read_file_binary(file_path);
    if (html.empty()) return rows;

    std::string rel_source = "htmls/" + file_path.filename().generic_string();
    std::string stem = file_path.stem().generic_string();

    html_parser::ParsedHtml parsed = html_parser::parse_html_document(html, rel_source, stem);

    // Первый проход: находим все строки с ценами
    std::vector<price_extractor::PriceMatch> matches(parsed.lines.size());
    for (size_t i = 0; i < parsed.lines.size(); ++i) {
        matches[i] = price_extractor::extract_price_from_line(parsed.lines[i]);
    }

    std::unordered_set<std::string> dedup_keys;

    for (size_t i = 0; i < parsed.lines.size(); ++i) {
        const auto& pm = matches[i];
        if (!pm.found) continue;

        std::string raw_service = pm.inline_service;
        if (raw_service.empty()) {
            raw_service = find_service_title_backward(parsed.lines, matches, i, parsed.meta.h1);
        }
        if (raw_service.empty()) raw_service = parsed.meta.title;
        if (raw_service.empty()) continue;

        bool matched_known = false;
        std::string canonical_op = normalizer::normalize_operation(raw_service, matched_known);
        if (known_only && !matched_known) continue;

        std::string norm_raw_service = text_utils::normalize_for_match(raw_service);
        std::string dedup_key = norm_raw_service + "|" + pm.price_type + "|" + pm.min_val + "|" + pm.max_val;
        if (!dedup_keys.insert(dedup_key).second) continue;

        OutputRow row;
        row.company = parsed.meta.company;
        row.operation = canonical_op;
        row.raw_price = pm.raw_price;
        row.price_type = pm.price_type;
        row.min_val = pm.min_val;
        row.max_val = pm.max_val;
        row.unit = normalizer::detect_unit(canonical_op, raw_service, pm.raw_price, pm.trailing_context);
        row.conditions = normalizer::detect_conditions(raw_service, pm.trailing_context, pm.price_type);
        row.source = parsed.meta.source_url;
        row.date_collected = date_str;

        if (!matched_known) {
            row.notes = "не в словаре";
        } else if (text_utils::normalize_for_match(canonical_op) != norm_raw_service) {
            row.notes = raw_service;
        }

        rows.push_back(std::move(row));
    }

    // Если на странице услуги не нашлось ни одной цены — фиксируем "цена отсутствует" (один из 6 типов из кейса)
    if (rows.empty() && !parsed.meta.h1.empty()) {
        bool matched_known = false;
        std::string canonical_op = normalizer::normalize_operation(parsed.meta.h1, matched_known);
        if (!known_only || matched_known) {
            OutputRow row;
            row.company = parsed.meta.company;
            row.operation = canonical_op;
            row.raw_price = "";
            row.price_type = "цена отсутствует";
            row.min_val = "";
            row.max_val = "";
            row.unit = normalizer::detect_unit(canonical_op, parsed.meta.h1, "", "");
            row.conditions = "unknown";
            row.source = parsed.meta.source_url;
            row.date_collected = date_str;
            row.notes = "цена не найдена на странице";
            rows.push_back(std::move(row));
        }
    }

    return rows;
}

int main(int argc, char* argv[]) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif

    fs::path htmls_dir = fs::exists("htmls") ? fs::path("htmls") : fs::path("../htmls");
    fs::path out_file = fs::exists("htmls") ? fs::path("out.txt") : fs::path("../out.txt");
    std::string date_str = current_date_ddmmyyyy();
    bool known_only = false;
    bool with_bom = false;

    std::vector<std::string> pos_args;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--known-only") {
            known_only = true;
        } else if (arg == "--bom") {
            with_bom = true;
        } else if (arg == "--date" && i + 1 < argc) {
            date_str = argv[++i];
        } else if (arg == "--input" && i + 1 < argc) {
            htmls_dir = argv[++i];
        } else if (arg == "--output" && i + 1 < argc) {
            out_file = argv[++i];
        } else {
            pos_args.push_back(arg);
        }
    }
    if (pos_args.size() >= 1) htmls_dir = pos_args[0];
    if (pos_args.size() >= 2) out_file = pos_args[1];

    if (!fs::exists(htmls_dir) || !fs::is_directory(htmls_dir)) {
        std::cerr << "[Ошибка] Папка с HTML не найдена: " << htmls_dir.generic_string() << "\n";
        return 1;
    }

    std::vector<fs::path> files;
    try {
        for (const auto& entry : fs::directory_iterator(htmls_dir)) {
            if (!entry.is_regular_file()) continue;
            std::string ext = text_utils::ascii_lower(entry.path().extension().generic_string());
            if (ext == ".html" || ext == ".htm") {
                files.push_back(entry.path());
            }
        }
    } catch (const fs::filesystem_error& e) {
        std::cerr << "[Ошибка чтения папки] " << e.what() << "\n";
        return 1;
    }

    std::sort(files.begin(), files.end());

    if (files.empty()) {
        std::cout << "В папке " << htmls_dir.generic_string() << " нет .html/.htm файлов.\n";
    }

    std::vector<OutputRow> all_rows;
    for (const auto& f : files) {
        auto file_rows = process_html_file(f, date_str, known_only);
        std::cout << "Обработан файл: " << f.filename().generic_string()
                  << " -> строк: " << file_rows.size() << "\n";
        all_rows.insert(all_rows.end(), file_rows.begin(), file_rows.end());
    }

    std::ofstream out(out_file, std::ios::binary);
    if (!out) {
        std::cerr << "[Ошибка] Не удалось открыть файл для записи: " << out_file.generic_string() << "\n";
        return 1;
    }

    if (with_bom) {
        out << "\xEF\xBB\xBF";
    }

    out << "Компания,Операция,Исходная цена,Тип цены,Мин,Макс,Единица,Условия,Источник,Дата сбора,Примечания\n";

    for (const auto& r : all_rows) {
        out << csv_escape(r.company) << ","
            << csv_escape(r.operation) << ","
            << csv_escape(r.raw_price) << ","
            << csv_escape(r.price_type) << ","
            << csv_escape(r.min_val) << ","
            << csv_escape(r.max_val) << ","
            << csv_escape(r.unit) << ","
            << csv_escape(r.conditions) << ","
            << csv_escape(r.source) << ","
            << csv_escape(r.date_collected) << ","
            << csv_escape(r.notes) << "\n";
    }

    std::cout << "Готово! Записано строк: " << all_rows.size()
              << " в файл " << out_file.generic_string() << "\n";
    return 0;
}