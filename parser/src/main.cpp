#include "html_parser.hpp"
#include "raw_extractor.hpp"
#include "text_utils.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <unordered_set>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace fs = std::filesystem;

struct SnapshotInput {
    std::string page_snapshot_id;
    std::string url;
    std::string downloaded_at;
    fs::path html_path;
};

struct RawOfferRow {
    long long id = 0;
    std::string page_snapshot_id;
    std::string run_id;
    std::string raw_operation;
    std::string raw_price;
    std::string raw_unit;
    std::string raw_conditions;
};

struct PageErrorRow {
    long long id = 0;
    std::string run_id;
    std::string url;
    std::string stage = "parse";
    int attempt = 1;
    std::string error_time;
    std::string reason;
};

static std::string now_iso_utc_or_local() {
    std::time_t now = std::time(nullptr);
    std::tm tm_buf{};
#ifdef _MSC_VER
    localtime_s(&tm_buf, &now);
#else
    std::tm* tmp = std::localtime(&now);
    if (tmp) tm_buf = *tmp;
#endif
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d:%02d",
                  tm_buf.tm_year + 1900, tm_buf.tm_mon + 1, tm_buf.tm_mday,
                  tm_buf.tm_hour, tm_buf.tm_min, tm_buf.tm_sec);
    return std::string(buf);
}

static std::string default_run_id() {
    std::time_t now = std::time(nullptr);
    std::tm tm_buf{};
#ifdef _MSC_VER
    localtime_s(&tm_buf, &now);
#else
    std::tm* tmp = std::localtime(&now);
    if (tmp) tm_buf = *tmp;
#endif
    char buf[32];
    std::snprintf(buf, sizeof(buf), "run_%04d%02d%02d_%02d%02d%02d",
                  tm_buf.tm_year + 1900, tm_buf.tm_mon + 1, tm_buf.tm_mday,
                  tm_buf.tm_hour, tm_buf.tm_min, tm_buf.tm_sec);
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

static std::vector<std::string> parse_csv_line(const std::string& line) {
    std::vector<std::string> cols;
    std::string cur;
    bool in_quotes = false;
    for (size_t i = 0; i < line.size(); ++i) {
        char c = line[i];
        if (in_quotes) {
            if (c == '"') {
                if (i + 1 < line.size() && line[i + 1] == '"') {
                    cur.push_back('"');
                    ++i;
                } else {
                    in_quotes = false;
                }
            } else {
                cur.push_back(c);
            }
        } else {
            if (c == '"') in_quotes = true;
            else if (c == ',') { cols.push_back(cur); cur.clear(); }
            else if (c != '\r') cur.push_back(c);
        }
    }
    cols.push_back(cur);
    return cols;
}

static std::string strip_bom(const std::string& s) {
    if (s.size() >= 3 && static_cast<unsigned char>(s[0]) == 0xEF &&
        static_cast<unsigned char>(s[1]) == 0xBB && static_cast<unsigned char>(s[2]) == 0xBF) {
        return s.substr(3);
    }
    return s;
}

static bool is_skip_title_candidate(const std::string& line_text) {
    std::string norm = text_utils::normalize_for_match(line_text);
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
    if (text_utils::utf8_char_count(norm) <= 35 &&
        (norm.find(" мин") != std::string::npos || norm.find(" час") != std::string::npos ||
         norm.find(" прием") != std::string::npos)) {
        return true;
    }

    if (line_text.find('_') != std::string::npos || line_text.find('@') != std::string::npos) return true;
    if (!text_utils::has_letters(line_text)) return true;

    if (!text_utils::has_cyrillic(line_text) && text_utils::utf8_char_count(line_text) <= 20) {
        for (char c : line_text) {
            if (text_utils::is_ascii_digit(c)) return true;
        }
    }

    size_t len = text_utils::utf8_char_count(line_text);
    if (len > 110) return true;
    if (len > 35 && (line_text.back() == '.' || line_text.back() == '!' || line_text.back() == '?')) {
        return true;
    }

    return false;
}

static std::string find_service_title_backward(const std::vector<html_parser::HtmlLine>& lines,
                                               const std::vector<raw_extractor::RawPriceMatch>& matches,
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

static std::vector<SnapshotInput> load_snapshots_csv(const fs::path& csv_path) {
    std::vector<SnapshotInput> list;
    std::ifstream in(csv_path, std::ios::binary);
    if (!in) return list;

    std::string line;
    bool first = true;
    while (std::getline(in, line)) {
        if (first) { line = strip_bom(line); first = false; continue; }
        if (text_utils::trim(line).empty()) continue;
        auto cols = parse_csv_line(line);
        if (cols.size() < 4) continue;
        SnapshotInput s;
        s.page_snapshot_id = text_utils::trim(cols[0]);
        s.url = text_utils::trim(cols[1]);
        s.downloaded_at = text_utils::trim(cols[2]);
        s.html_path = fs::path(text_utils::trim(cols[3]));
        if (!s.page_snapshot_id.empty()) list.push_back(std::move(s));
    }
    return list;
}

static std::vector<SnapshotInput> scan_htmls_dir(const fs::path& htmls_dir) {
    std::vector<fs::path> files;
    for (const auto& entry : fs::directory_iterator(htmls_dir)) {
        if (!entry.is_regular_file()) continue;
        std::string ext = text_utils::ascii_lower(entry.path().extension().generic_string());
        if (ext == ".html" || ext == ".htm") files.push_back(entry.path());
    }
    std::sort(files.begin(), files.end());

    std::vector<SnapshotInput> list;
    for (size_t i = 0; i < files.size(); ++i) {
        SnapshotInput s;
        s.page_snapshot_id = std::to_string(i + 1);
        s.html_path = files[i];
        s.url = ""; // Будет извлечён из HTML (canonical / saved from url)
        list.push_back(std::move(s));
    }
    return list;
}

static std::unordered_set<std::string> load_done_snapshots(const fs::path& state_path,
                                                           const std::string& run_id) {
    std::unordered_set<std::string> done;
    std::ifstream in(state_path, std::ios::binary);
    if (!in) return done;

    std::string line;
    bool first = true;
    while (std::getline(in, line)) {
        if (first) { line = strip_bom(line); first = false; continue; }
        auto cols = parse_csv_line(line);
        if (cols.size() >= 3 && cols[0] == run_id && cols[1] == "parse" && !cols[2].empty()) {
            done.insert(cols[2]);
        }
    }
    return done;
}

static long long load_max_id(const fs::path& csv_path) {
    std::ifstream in(csv_path, std::ios::binary);
    if (!in) return 0;
    long long max_id = 0;
    std::string line;
    bool first = true;
    while (std::getline(in, line)) {
        if (first) { line = strip_bom(line); first = false; continue; }
        auto cols = parse_csv_line(line);
        if (!cols.empty() && !cols[0].empty()) {
            try { max_id = std::max(max_id, std::stoll(cols[0])); } catch (...) {}
        }
    }
    return max_id;
}

int main(int argc, char* argv[]) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif

    fs::path base_dir = fs::exists("htmls") ? fs::path(".") : fs::path("..");
    fs::path htmls_dir = base_dir / "htmls";
    fs::path snapshots_csv;
    fs::path raw_offers_file = base_dir / "raw_offers.csv";
    fs::path state_file = base_dir / "state.csv";
    fs::path errors_file = base_dir / "page_errors.csv";
    fs::path log_file = base_dir / "parser.log";

    std::string run_id = default_run_id();
    size_t batch_size = 0; // 0 = обработать всё за один батч
    bool resume = false;
    bool with_bom = false;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--snapshots" && i + 1 < argc) snapshots_csv = argv[++i];
        else if (arg == "--input" && i + 1 < argc) htmls_dir = argv[++i];
        else if (arg == "--raw-offers" && i + 1 < argc) raw_offers_file = argv[++i];
        else if (arg == "--state" && i + 1 < argc) state_file = argv[++i];
        else if (arg == "--errors" && i + 1 < argc) errors_file = argv[++i];
        else if (arg == "--log" && i + 1 < argc) log_file = argv[++i];
        else if (arg == "--run-id" && i + 1 < argc) run_id = argv[++i];
        else if (arg == "--batch-size" && i + 1 < argc) batch_size = static_cast<size_t>(std::stoul(argv[++i]));
        else if (arg == "--resume") resume = true;
        else if (arg == "--bom") with_bom = true;
    }

    std::ofstream log_out(log_file, std::ios::binary | std::ios::app);
    auto write_log = [&](const std::string& msg) {
        std::string line = "[" + now_iso_utc_or_local() + "] [" + run_id + "] " + msg + "\n";
        std::cout << msg << "\n";
        if (log_out) log_out << line;
    };

    std::vector<SnapshotInput> snapshots;
    if (!snapshots_csv.empty()) {
        snapshots = load_snapshots_csv(snapshots_csv);
    } else if (fs::exists(htmls_dir) && fs::is_directory(htmls_dir)) {
        snapshots = scan_htmls_dir(htmls_dir);
    } else {
        write_log("[Ошибка] Не найден ни --snapshots, ни папка " + htmls_dir.generic_string());
        return 1;
    }

    std::unordered_set<std::string> done_ids;
    if (resume && fs::exists(state_file)) {
        done_ids = load_done_snapshots(state_file, run_id);
    }

    std::vector<SnapshotInput> pending;
    for (auto& s : snapshots) {
        if (done_ids.find(s.page_snapshot_id) == done_ids.end()) {
            pending.push_back(std::move(s));
        }
    }

    auto open_csv = [&](const fs::path& p, const std::string& header, bool append_mode) {
        bool exists_nonempty = append_mode && fs::exists(p) && fs::file_size(p) > 0;
        std::ios::openmode mode = std::ios::binary | (append_mode ? std::ios::app : std::ios::trunc);
        std::ofstream f(p, mode);
        if (f && !exists_nonempty) {
            if (with_bom) f << "\xEF\xBB\xBF";
            f << header << "\n";
        }
        return f;
    };

    long long next_offer_id = resume ? (load_max_id(raw_offers_file) + 1) : 1;
    long long next_error_id = resume ? (load_max_id(errors_file) + 1) : 1;

    std::ofstream raw_out = open_csv(
        raw_offers_file,
        "id,page_snapshot_id,run_id,исходная операция,исходная цена,исходная единица,исходные условия",
        resume
    );
    std::ofstream state_out = open_csv(
        state_file,
        "run_id,stage,page_snapshot_id,dataset_snapshot_id",
        resume
    );
    std::ofstream err_out = open_csv(
        errors_file,
        "id,run_id,URL,этап,номер попытки,время ошибки,причина",
        resume
    );

    if (!raw_out || !state_out || !err_out) {
        write_log("[Ошибка] Не удалось открыть выходные CSV-файлы на запись");
        return 1;
    }

    size_t step = (batch_size > 0) ? batch_size : std::max<size_t>(1, pending.size());
    size_t total_offers = 0;
    size_t total_errors = 0;
    auto t_all_start = std::chrono::steady_clock::now();

    write_log("Старт парсинга. Всего снимков: " + std::to_string(snapshots.size()) +
              ", к обработке: " + std::to_string(pending.size()));

    for (size_t offset = 0; offset < pending.size(); offset += step) {
        size_t end = std::min(pending.size(), offset + step);
        auto t_batch_start = std::chrono::steady_clock::now();
        size_t batch_offers = 0;

        for (size_t idx = offset; idx < end; ++idx) {
            const auto& snap = pending[idx];
            std::string fallback_src = snap.url.empty()
                ? ("htmls/" + snap.html_path.filename().generic_string())
                : snap.url;

            std::string html = read_file_binary(snap.html_path);
            if (html.empty()) {
                PageErrorRow err;
                err.id = next_error_id++;
                err.run_id = run_id;
                err.url = fallback_src;
                err.error_time = now_iso_utc_or_local();
                err.reason = "empty_or_unreadable_html";
                err_out << err.id << "," << csv_escape(err.run_id) << "," << csv_escape(err.url) << ","
                        << err.stage << "," << err.attempt << "," << csv_escape(err.error_time) << ","
                        << csv_escape(err.reason) << "\n";
                ++total_errors;
                continue;
            }

            html_parser::ParsedHtml parsed = html_parser::parse_html_document(html, fallback_src);
            std::string effective_url = snap.url.empty() ? parsed.meta.source_url : snap.url;

            std::vector<raw_extractor::RawPriceMatch> matches(parsed.lines.size());
            for (size_t i = 0; i < parsed.lines.size(); ++i) {
                matches[i] = raw_extractor::extract_raw_price_from_line(parsed.lines[i]);
            }

            std::unordered_set<std::string> dedup;
            size_t page_offers = 0;

            for (size_t i = 0; i < parsed.lines.size(); ++i) {
                const auto& pm = matches[i];
                if (!pm.found) continue;

                std::string raw_op = pm.inline_service;
                if (raw_op.empty()) {
                    raw_op = find_service_title_backward(parsed.lines, matches, i, parsed.meta.h1);
                }
                if (raw_op.empty()) raw_op = parsed.meta.title;
                if (raw_op.empty()) continue;

                std::string dedup_key = text_utils::normalize_for_match(raw_op) + "|" + pm.raw_price;
                if (!dedup.insert(dedup_key).second) continue;

                std::string raw_unit = pm.raw_unit.empty()
                    ? raw_extractor::extract_explicit_raw_unit(raw_op)
                    : pm.raw_unit;
                std::string raw_cond = pm.raw_conditions.empty()
                    ? raw_extractor::extract_explicit_raw_conditions(raw_op)
                    : pm.raw_conditions;

                raw_out << next_offer_id++ << ","
                        << csv_escape(snap.page_snapshot_id) << ","
                        << csv_escape(run_id) << ","
                        << csv_escape(raw_op) << ","
                        << csv_escape(pm.raw_price) << ","
                        << csv_escape(raw_unit) << ","
                        << csv_escape(raw_cond) << "\n";
                ++page_offers;
                ++batch_offers;
                ++total_offers;
            }

            // Если ни одной цены не найдено, но заголовок услуги есть -> фиксируем сырую строку без цены
            if (page_offers == 0 && !parsed.meta.h1.empty()) {
                raw_out << next_offer_id++ << ","
                        << csv_escape(snap.page_snapshot_id) << ","
                        << csv_escape(run_id) << ","
                        << csv_escape(parsed.meta.h1) << ","
                        << ",,," << "\n";
                ++page_offers;
                ++batch_offers;
                ++total_offers;
            } else if (page_offers == 0) {
                PageErrorRow err;
                err.id = next_error_id++;
                err.run_id = run_id;
                err.url = effective_url;
                err.error_time = now_iso_utc_or_local();
                err.reason = "no_offers_and_no_h1_extracted";
                err_out << err.id << "," << csv_escape(err.run_id) << "," << csv_escape(err.url) << ","
                        << err.stage << "," << err.attempt << "," << csv_escape(err.error_time) << ","
                        << csv_escape(err.reason) << "\n";
                ++total_errors;
                continue;
            }

            // Фиксируем успешный этап в state (ровно page_snapshot_id, как на схеме)
            state_out << csv_escape(run_id) << ",parse," << csv_escape(snap.page_snapshot_id) << ",\n";
        }

        raw_out.flush();
        state_out.flush();
        err_out.flush();

        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - t_batch_start).count();
        write_log("Батч [" + std::to_string(offset) + ".." + std::to_string(end) +
                  ") -> raw_offers: " + std::to_string(batch_offers) + " за " + std::to_string(ms) + " мс");
    }

    auto total_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - t_all_start).count();
    write_log("Готово за " + std::to_string(total_ms) + " мс. Всего raw_offers: " +
              std::to_string(total_offers) + ", ошибок: " + std::to_string(total_errors));
    return 0;
}