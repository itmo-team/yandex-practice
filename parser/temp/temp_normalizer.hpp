#include "../src/text_utils.hpp"
#include "normalizer.hpp"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <unordered_map>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace fs = std::filesystem;

static std::vector<std::string> parse_csv_line(const std::string& line) {
    std::vector<std::string> cols;
    std::string cur;
    bool in_quotes = false;
    for (size_t i = 0; i < line.size(); ++i) {
        char c = line[i];
        if (in_quotes) {
            if (c == '"') {
                if (i + 1 < line.size() && line[i + 1] == '"') { cur.push_back('"'); ++i; }
                else in_quotes = false;
            } else cur.push_back(c);
        } else {
            if (c == '"') in_quotes = true;
            else if (c == ',') { cols.push_back(cur); cur.clear(); }
            else if (c != '\r') cur.push_back(c);
        }
    }
    cols.push_back(cur);
    return cols;
}

static std::string csv_escape(const std::string& field) {
    bool need_quotes = false;
    for (char c : field) {
        if (c == ',' || c == '"' || c == '\n' || c == '\r') { need_quotes = true; break; }
    }
    if (!need_quotes) return field;
    std::string out = "\"";
    for (char c : field) out += (c == '"') ? "\"\"" : std::string(1, c);
    return out + "\"";
}

static std::string strip_bom(const std::string& s) {
    if (s.size() >= 3 && static_cast<unsigned char>(s[0]) == 0xEF &&
        static_cast<unsigned char>(s[1]) == 0xBB && static_cast<unsigned char>(s[2]) == 0xBF) {
        return s.substr(3);
    }
    return s;
}

static void classify_price(const std::string& raw_price,
                           std::string& out_type,
                           std::string& out_min,
                           std::string& out_max) {
    std::string norm = text_utils::normalize_for_match(raw_price);
    if (norm.empty()) { out_type = "цена отсутствует"; return; }
    if (norm.find("договорен") != std::string::npos || norm.find("запрос") != std::string::npos) {
        out_type = "по договорённости"; return;
    }
    if (norm.find("бесплатно") != std::string::npos) {
        out_type = "ноль при условии"; out_min = "0"; out_max = "0"; return;
    }

    std::vector<std::string> nums;
    std::string cur;
    for (size_t i = 0; i < norm.size(); ++i) {
        if (text_utils::is_ascii_digit(norm[i])) cur.push_back(norm[i]);
        else if (norm[i] == ' ' && !cur.empty() && i + 3 < norm.size() &&
                 text_utils::is_ascii_digit(norm[i + 1]) &&
                 text_utils::is_ascii_digit(norm[i + 2]) &&
                 text_utils::is_ascii_digit(norm[i + 3])) {
            continue;
        } else if (!cur.empty()) {
            nums.push_back(cur);
            cur.clear();
        }
    }
    if (!cur.empty()) nums.push_back(cur);

    if (nums.size() >= 2) {
        out_type = "диапазон"; out_min = nums[0]; out_max = nums[1];
    } else if (nums.size() == 1) {
        if (nums[0] == "0") { out_type = "ноль при условии"; out_min = "0"; out_max = "0"; }
        else if (norm.rfind("от ", 0) == 0) { out_type = "от"; out_min = nums[0]; }
        else if (norm.rfind("до ", 0) == 0) { out_type = "до"; out_max = nums[0]; }
        else { out_type = "точная"; out_min = nums[0]; out_max = nums[0]; }
    } else {
        out_type = "цена отсутствует";
    }
}

int main(int argc, char* argv[]) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
    fs::path raw_file = "raw_offers.csv";
    fs::path out_file = "out.txt";
    bool with_bom = false;

    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--raw" && i + 1 < argc) raw_file = argv[++i];
        else if (a == "--output" && i + 1 < argc) out_file = argv[++i];
        else if (a == "--bom") with_bom = true;
    }

    std::ifstream in(raw_file, std::ios::binary);
    if (!in) {
        std::cerr << "[Ошибка] Не найден " << raw_file.generic_string() << "\n";
        return 1;
    }

    std::ofstream out(out_file, std::ios::binary);
    if (with_bom) out << "\xEF\xBB\xBF";
    out << "raw_offer_id,page_snapshot_id,Операция,Исходная цена,Тип цены,Мин,Макс,Единица,Условия,Примечания\n";

    std::string line;
    bool first = true;
    size_t count = 0;
    while (std::getline(in, line)) {
        if (first) { line = strip_bom(line); first = false; continue; }
        if (text_utils::trim(line).empty()) continue;
        auto cols = parse_csv_line(line);
        if (cols.size() < 7) continue;

        const std::string& id = cols[0];
        const std::string& snap_id = cols[1];
        const std::string& raw_op = cols[3];
        const std::string& raw_price = cols[4];
        const std::string& raw_unit = cols[5];
        const std::string& raw_cond = cols[6];

        bool matched = false;
        std::string op = normalizer::normalize_operation(raw_op, matched);
        std::string ptype, pmin, pmax;
        classify_price(raw_price, ptype, pmin, pmax);

        std::string unit = raw_unit.empty()
            ? normalizer::detect_unit(op, raw_op, raw_price, "")
            : raw_unit;
        std::string cond = raw_cond.empty()
            ? normalizer::detect_conditions(raw_op, "", ptype)
            : raw_cond;

        out << csv_escape(id) << "," << csv_escape(snap_id) << ","
            << csv_escape(op) << "," << csv_escape(raw_price) << ","
            << csv_escape(ptype) << "," << csv_escape(pmin) << ","
            << csv_escape(pmax) << "," << csv_escape(unit) << ","
            << csv_escape(cond) << "," << csv_escape(matched ? raw_op : "не в словаре") << "\n";
        ++count;
    }

    std::cout << "[temp_normalizer] Нормализовано строк: " << count
              << " -> " << out_file.generic_string() << "\n";
    return 0;
}