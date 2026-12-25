#include "modules/dashboard/dashboard.h"

#include <cmath>
#include <cstdint>
#include <iomanip>
#include <sstream>
#include <string_view>

namespace prices {
namespace {

    std::string EscapeHtml(std::string_view value) {
        std::string escaped;
        escaped.reserve(value.size());

        for (const char character : value) {
            switch (character) {
                case '&':
                    escaped += "&amp;";
                    break;
                case '<':
                    escaped += "&lt;";
                    break;
                case '>':
                    escaped += "&gt;";
                    break;
                case '\"':
                    escaped += "&quot;";
                    break;
                case '\'':
                    escaped += "&#39;";
                    break;
                default:
                    escaped += character;
                    break;
            }
        }

        return escaped;
    }

    std::string PriceTypeName(PriceType type) {
        switch (type) {
            case PriceType::kExact:
                return "Точная цена";
            case PriceType::kFrom:
                return "Цена от";
            case PriceType::kRange:
                return "Диапазон";
            case PriceType::kConditionalZero:
                return "Нулевая при условии";
            case PriceType::kNegotiated:
                return "По договорённости";
            case PriceType::kMissing:
                return "Цена отсутствует";
        }
        return "Неизвестный тип";
    }

    std::string PriceTypeKey(PriceType type) {
        switch (type) {
            case PriceType::kExact:
                return "exact";
            case PriceType::kFrom:
                return "from";
            case PriceType::kRange:
                return "range";
            case PriceType::kConditionalZero:
                return "conditional-zero";
            case PriceType::kNegotiated:
                return "negotiated";
            case PriceType::kMissing:
                return "missing";
        }
        return "unknown";
    }

    std::string PageStatusName(PageStatus status) {
        switch (status) {
            case PageStatus::kProcessed:
                return "Обработана";
            case PageStatus::kUnavailable:
                return "Недоступна";
            case PageStatus::kFailed:
                return "Ошибка обработки";
        }
        return "Неизвестный статус";
    }

    std::string Number(std::size_t value) {
        return std::to_string(value);
    }

    std::string Money(const std::optional<double>& kopecks) {
        if (!kopecks.has_value() || !std::isfinite(*kopecks)) {
            return "—";
        }

        std::ostringstream output;
        output << std::fixed << std::setprecision(2) << (*kopecks / 100.0) << " ₽";
        return output.str();
    }

    std::string SortValue(const std::optional<double>& value) {
        if (!value.has_value() || !std::isfinite(*value)) {
            return "";
        }

        std::ostringstream output;
        output << std::setprecision(15) << *value;
        return output.str();
    }

    std::string PercentileRange(const GroupStats& group) {
        if (!group.p25_kopecks.has_value() || !group.p75_kopecks.has_value()) {
            return "—";
        }
        return Money(group.p25_kopecks) + " – " + Money(group.p75_kopecks);
    }

    void RenderSummary(
        std::ostringstream& html,
        SnapshotId snapshot_id,
        const std::vector<GroupStats>& groups) {
        std::size_t offer_count = 0;
        for (const auto& group : groups) {
            offer_count += group.offer_count;
        }

        html << "<section class=\"summary\" aria-label=\"Сводные показатели\">"
             << "<article class=\"metric\"><span>Снимок</span><strong>#"
             << snapshot_id << "</strong></article>"
             << "<article class=\"metric\"><span>Группы цен</span><strong>"
             << groups.size() << "</strong></article>"
             << "<article class=\"metric\"><span>Предложения в группах</span><strong>"
             << offer_count << "</strong></article>"
             << "<article class=\"metric\"><span>Компаний по группам</span><strong>"
             << "см. таблицу</strong></article>"
             << "</section>";
    }

    void RenderStatsTable(std::ostringstream& html, const std::vector<GroupStats>& groups) {
        html << "<section class=\"panel\"><div class=\"section-heading\"><div>"
             << "<p class=\"eyebrow\">Срез данных</p><h2>Цены по группам</h2>"
             << "</div><p class=\"muted\">Сопоставляйте строки одного города, услуги, "
             << "единицы, состава и типа цены.</p></div>"
             << "<label class=\"search-bar\"><svg viewBox=\"0 0 24 24\" aria-hidden=\"true\">"
             << "<circle cx=\"10.8\" cy=\"10.8\" r=\"6.3\"/><path d=\"m15.5 15.5 4.2 4.2\"/>"
             << "</svg><span class=\"sr-only\">Поиск по городу, операции или составу</span>"
             << "<input id=\"table-search\" type=\"search\" placeholder=\"Найти город, услугу или состав\" autocomplete=\"off\">"
             << "<span class=\"search-hint\">Поиск по таблице</span></label>"
             << "<details class=\"table-settings\" id=\"table-settings\">"
             << "<summary class=\"settings-summary\"><span class=\"settings-glyph\" aria-hidden=\"true\">"
             << "<svg viewBox=\"0 0 24 24\"><path d=\"M4 7h9m4 0h3M4 17h3m4 0h9\"/>"
             << "<circle cx=\"15\" cy=\"7\" r=\"2\"/><circle cx=\"9\" cy=\"17\" r=\"2\"/></svg></span>"
             << "<span class=\"settings-copy\"><strong>Фильтры и сортировка</strong>"
             << "<small>Поиск и порядок строк</small></span>"
             << "<span class=\"settings-summary-spacer\"></span>"
             << "<span class=\"result-count\" id=\"table-result-count\" aria-live=\"polite\"></span>"
             << "<span class=\"settings-chevron\" aria-hidden=\"true\"></span></summary>"
             << "<div class=\"table-tools\" aria-label=\"Управление таблицей\">"
             << "<label class=\"table-control\"><span>Сортировка</span><select id=\"table-sort\">"
             << "<option value=\"original\">По исходному порядку</option>"
             << "<option value=\"price-asc\">Цена: дешевле сначала</option>"
             << "<option value=\"price-desc\">Цена: дороже сначала</option>"
             << "<option value=\"companies-desc\">Компаний: больше сначала</option>"
             << "<option value=\"offers-desc\">Предложений: больше сначала</option>"
             << "</select></label>"
             << "<label class=\"table-control type-control\"><span>Тип цены</span><select id=\"table-type\">"
             << "<option value=\"all\">Все типы</option>"
             << "<option value=\"exact\">Точная цена</option>"
             << "<option value=\"from\">Цена от</option>"
             << "<option value=\"range\">Диапазон</option>"
             << "<option value=\"conditional-zero\">Нулевая при условии</option>"
             << "<option value=\"negotiated\">По договорённости</option>"
             << "<option value=\"missing\">Цена отсутствует</option>"
             << "</select></label>"
             << "<label class=\"price-toggle\"><input id=\"include-non-exact\" type=\"checkbox\" checked>"
             << "<span>Показывать строки без точной цены</span></label>"
             << "</div></details><div class=\"table-wrap\"><table id=\"price-table\"><thead><tr>"
             << "<th scope=\"col\">Город</th><th scope=\"col\">Операция</th>"
             << "<th scope=\"col\">Состав</th><th scope=\"col\">Единица</th>"
             << "<th scope=\"col\">Тип цены</th><th scope=\"col\">Предложения</th>"
             << "<th scope=\"col\">Компании</th><th scope=\"col\">Медиана</th>"
             << "<th scope=\"col\">p25–p75</th></tr></thead><tbody id=\"price-table-body\">";

        for (const auto& group : groups) {
            html << "<tr data-price-type=\"" << PriceTypeKey(group.group.price_type)
                 << "\" data-exact=\"" << (group.group.price_type == PriceType::kExact ? "true" : "false")
                 << "\" data-price=\"" << SortValue(group.median_kopecks)
                 << "\" data-offers=\"" << group.offer_count
                 << "\" data-companies=\"" << group.company_count << "\"><td>"
                 << EscapeHtml(group.group.city)
                 << "</td><td>" << EscapeHtml(group.group.operation)
                 << "</td><td>" << EscapeHtml(group.group.composition)
                 << "</td><td>" << EscapeHtml(group.group.unit)
                 << "</td><td><span class=\"badge\">"
                 << EscapeHtml(PriceTypeName(group.group.price_type))
                 << "</span></td><td>" << Number(group.offer_count)
                 << "</td><td>" << Number(group.company_count)
                 << "</td><td class=\"price\">" << Money(group.median_kopecks)
                 << "</td><td>" << PercentileRange(group) << "</td></tr>";
        }

        html << "<tr id=\"table-empty-state\" hidden><td class=\"empty\" colspan=\"9\">"
             << "Нет строк по выбранным условиям. Измените поиск или фильтры.</td></tr>"
             << "</tbody></table></div></section>";
    }

    void RenderDiff(std::ostringstream& html, const SnapshotDiff& diff) {
        std::size_t processed = 0;
        std::size_t unavailable = 0;
        std::size_t failed = 0;
        for (const auto& page : diff.pages) {
            switch (page.status) {
                case PageStatus::kProcessed:
                    ++processed;
                    break;
                case PageStatus::kUnavailable:
                    ++unavailable;
                    break;
                case PageStatus::kFailed:
                    ++failed;
                    break;
            }
        }

        html << "<section class=\"panel\"><div class=\"section-heading\"><div>"
             << "<p class=\"eyebrow\">Обновление</p><h2>Изменения снимка</h2>"
             << "</div><p class=\"muted\">Снимок #" << diff.snapshot_id;
        if (diff.previous_id.has_value()) {
            html << " сравнивается со снимком #" << *diff.previous_id;
        } else {
            html << " не имеет предыдущего снимка для сравнения";
        }
        html << "</p></div><div class=\"change-grid\">"
             << "<div><span>Новые</span><strong>" << diff.added.size() << "</strong></div>"
             << "<div><span>Изменившиеся</span><strong>" << diff.changed.size() << "</strong></div>"
             << "<div><span>Исчезнувшие</span><strong>" << diff.removed.size() << "</strong></div>"
             << "<div><span>Затронутые группы</span><strong>" << diff.affected_groups.size()
             << "</strong></div></div><p class=\"source-summary\">Страницы: обработано "
             << processed << ", недоступно " << unavailable << ", с ошибкой " << failed
             << ".</p>";

        if (unavailable + failed > 0) {
            html << "<div class=\"table-wrap compact\"><table><thead><tr>"
                 << "<th scope=\"col\">Источник</th><th scope=\"col\">Состояние</th>"
                 << "</tr></thead><tbody>";
            for (const auto& page : diff.pages) {
                if (page.status == PageStatus::kProcessed) {
                    continue;
                }
                html << "<tr><td>" << EscapeHtml(page.source_id)
                     << "</td><td>" << EscapeHtml(PageStatusName(page.status))
                     << "</td></tr>";
            }
            html << "</tbody></table></div>";
        }

        html << "</section>";
    }

}  // namespace

    std::string Dashboard::Render(
        SnapshotId snapshot_id,
        const std::vector<GroupStats>& groups,
        const std::optional<SnapshotDiff>& diff) const {
        std::ostringstream html;
        html << R"HTML(<!doctype html>
<html lang="ru" data-theme="system">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>Дашборд цен · снимок #)HTML"
             << snapshot_id << R"HTML(</title>
  <style>
    :root { color-scheme: light; font-family: "YS Text", "Helvetica Neue", Arial, sans-serif; color: var(--text); background: var(--page-bg); --page-bg: #f5f5f5; --ambient-glow: #fff0ec; --hero-glow: #ffded5; --text: #222; --text-secondary: #666; --text-muted: #777; --text-faint: #888; --surface: #fff; --surface-soft: #fcfcfc; --surface-subtle: #fafafa; --line: #ebebeb; --line-soft: #ededed; --line-strong: #dedede; --row-hover: #fff5f1; --warm-surface: #fffaf9; --warm-surface-hover: #fff4f0; --warm-line: #f1d8d2; --panel-hover-line: #e7d6d2; --accent-strong: #d9361a; --accent-text: #b82f17; --accent-soft: #ffe7e0; --accent-soft-hover: #ffd9ce; --accent-border: #f3d3cb; }
    html[data-theme="dark"] { color-scheme: dark; --page-bg: #171717; --ambient-glow: #38211d; --hero-glow: #543027; --text: #f2f2f2; --text-secondary: #b6b6b6; --text-muted: #a5a5a5; --text-faint: #929292; --surface: #222; --surface-soft: #282828; --surface-subtle: #2b2b2b; --line: #393939; --line-soft: #353535; --line-strong: #4a4a4a; --row-hover: #30221f; --warm-surface: #29211f; --warm-surface-hover: #33231e; --warm-line: #51352d; --panel-hover-line: #503d38; --accent-strong: #ff8068; --accent-text: #ff9b87; --accent-soft: #48271f; --accent-soft-hover: #593027; --accent-border: #694036; }
    @media (prefers-color-scheme: dark) {
      html[data-theme="system"] { color-scheme: dark; --page-bg: #171717; --ambient-glow: #38211d; --hero-glow: #543027; --text: #f2f2f2; --text-secondary: #b6b6b6; --text-muted: #a5a5a5; --text-faint: #929292; --surface: #222; --surface-soft: #282828; --surface-subtle: #2b2b2b; --line: #393939; --line-soft: #353535; --line-strong: #4a4a4a; --row-hover: #30221f; --warm-surface: #29211f; --warm-surface-hover: #33231e; --warm-line: #51352d; --panel-hover-line: #503d38; --accent-strong: #ff8068; --accent-text: #ff9b87; --accent-soft: #48271f; --accent-soft-hover: #593027; --accent-border: #694036; }
    }
    * { box-sizing: border-box; }
    body { min-height: 100vh; margin: 0; color: var(--text); background: radial-gradient(ellipse at 85% 7%, var(--ambient-glow) 0, transparent 28%), var(--page-bg); transition: background-color .25s ease, color .25s ease; }
    .page { width: min(1240px, calc(100% - 48px)); margin: 0 auto; padding: 0 0 68px; animation: page-enter .7s cubic-bezier(.2,.75,.25,1) both; }
    .topbar { position: relative; z-index: 20; height: 72px; display: flex; align-items: center; gap: 12px; border-bottom: 1px solid var(--line); margin-bottom: 40px; animation: fade-down .55s ease-out both; }
    .brand { display: inline-flex; align-items: center; gap: 9px; color: var(--text); font-size: 18px; font-weight: 750; letter-spacing: -.04em; }
    .brand-mark { display: grid; width: 30px; height: 30px; place-items: center; border-radius: 10px; color: #fff; background: #fc3f1d; box-shadow: 0 5px 12px #fc3f1d3b; font-size: 21px; font-weight: 800; line-height: 1; transition: transform .25s ease, box-shadow .25s ease; }
    .brand:hover .brand-mark { transform: rotate(-8deg) scale(1.08); box-shadow: 0 8px 18px #fc3f1d55; }
    .brand-divider { width: 1px; height: 22px; margin: 0 3px; background: var(--line-strong); }
    .brand-section { color: var(--text-muted); font-size: 14px; }
    .topbar-spacer { flex: 1; }
    .snapshot-chip { display: inline-flex; align-items: center; gap: 8px; padding: 8px 12px; border: 1px solid var(--warm-line); border-radius: 999px; background: var(--warm-surface); color: var(--accent-strong); font-size: 12px; }
    .snapshot-chip::before { width: 7px; height: 7px; border-radius: 50%; background: #fc3f1d; box-shadow: 0 0 0 0 #fc3f1d66; content: ""; animation: status-pulse 2s ease-out infinite; }
    main > header { position: relative; isolation: isolate; padding: 2px 0 5px; }
    main > header::before { position: absolute; z-index: -1; top: -42px; right: 2%; width: 310px; height: 220px; border-radius: 50%; background: radial-gradient(ellipse, var(--hero-glow) 0, transparent 72%); content: ""; animation: glow-drift 9s ease-in-out infinite alternate; }
    .eyebrow { margin: 0 0 8px; color: var(--accent-strong); font-size: 12px; font-weight: 700; letter-spacing: .08em; text-transform: uppercase; }
    h1 { margin: 0; font-size: clamp(34px, 5vw, 48px); font-weight: 750; letter-spacing: -.045em; line-height: 1.08; }
    h1::after { display: block; width: 48px; height: 5px; margin-top: 13px; border-radius: 5px; background: #fc3f1d; content: ""; transform-origin: left; animation: accent-grow .7s .25s cubic-bezier(.2,.75,.25,1) both; }
    h2 { margin: 0; font-size: 20px; font-weight: 700; letter-spacing: -.025em; }
    .intro { max-width: 760px; margin: 14px 0 28px; color: var(--text-secondary); font-size: 16px; line-height: 1.55; }
    .summary { display: grid; grid-template-columns: repeat(4, minmax(0, 1fr)); gap: 14px; margin-bottom: 18px; }
    .metric, .panel { border: 1px solid var(--line); border-radius: 18px; background: var(--surface); box-shadow: 0 2px 8px #00000008; }
    .metric { position: relative; min-height: 116px; overflow: hidden; padding: 19px 20px; animation: card-fade .55s ease both; transition: transform .25s ease, box-shadow .25s ease, border-color .25s ease; }
    .metric:nth-child(2) { animation-delay: .08s; }
    .metric:nth-child(3) { animation-delay: .16s; }
    .metric:nth-child(4) { animation-delay: .24s; }
    .metric:hover { transform: translateY(-5px); border-color: #f3c4b9; box-shadow: 0 12px 28px #fc3f1d18; }
    .metric::before { position: absolute; top: 0; left: 20px; width: 34px; height: 3px; border-radius: 0 0 4px 4px; background: #fc3f1d; content: ""; }
    .metric span, .change-grid span { display: block; color: var(--text-muted); font-size: 13px; }
    .metric strong { display: block; margin-top: 12px; color: var(--accent-strong); font-size: 27px; font-weight: 700; letter-spacing: -.035em; }
    .metric:last-child strong { font-size: 16px; }
    .panel { margin-top: 16px; padding: 24px; animation: card-enter .65s .2s cubic-bezier(.2,.75,.25,1) both; transition: box-shadow .25s ease, border-color .25s ease; }
    .panel:hover { border-color: var(--panel-hover-line); box-shadow: 0 8px 24px #00000012; }
    .section-heading { display: flex; justify-content: space-between; align-items: end; gap: 24px; margin-bottom: 18px; }
    .muted { max-width: 470px; margin: 0; color: var(--text-muted); font-size: 13px; line-height: 1.55; text-align: right; }
    .theme-picker { position: relative; z-index: 5; flex: 0 0 auto; }
    .theme-trigger { display: flex; width: 142px; min-height: 38px; align-items: center; justify-content: space-between; gap: 14px; padding: 0 11px; border: 1px solid var(--line-strong); border-radius: 11px; background: var(--surface); color: var(--text); font: inherit; font-size: 12px; text-align: left; cursor: pointer; transition: border-color .2s ease, box-shadow .2s ease, background-color .2s ease; }
    .theme-trigger:hover, .theme-trigger[aria-expanded="true"] { border-color: var(--accent-border); }
    .theme-trigger:focus-visible { outline: 0; border-color: #fc3f1d; box-shadow: 0 0 0 3px #fc3f1d1c; }
    .theme-trigger-chevron { width: 8px; height: 8px; flex: 0 0 auto; margin: -4px 2px 0 0; border-right: 1.5px solid var(--text-muted); border-bottom: 1.5px solid var(--text-muted); transform: rotate(45deg); transition: transform .2s ease; }
    .theme-trigger[aria-expanded="true"] .theme-trigger-chevron { margin-top: 4px; transform: rotate(225deg); }
    .theme-menu { position: absolute; top: calc(100% + 8px); right: 0; z-index: 10; width: 174px; padding: 5px; border: 1px solid var(--line); border-radius: 13px; background: var(--surface); box-shadow: 0 14px 34px #00000024; animation: menu-enter .16s ease-out both; }
    .theme-menu[hidden] { display: none; }
    .theme-option { display: flex; width: 100%; min-height: 38px; align-items: center; justify-content: space-between; padding: 0 10px; border: 0; border-radius: 9px; background: transparent; color: var(--text-secondary); font: inherit; font-size: 12px; text-align: left; cursor: pointer; transition: background-color .16s ease, color .16s ease; }
    .theme-option:hover, .theme-option:focus-visible { outline: 0; background: var(--surface-soft); color: var(--text); }
    .theme-option[aria-checked="true"] { background: var(--accent-soft); color: var(--accent-text); font-weight: 700; }
    .theme-option[aria-checked="true"]::after { color: var(--accent-strong); content: "✓"; font-size: 14px; }
    .sr-only { position: absolute; width: 1px; height: 1px; overflow: hidden; clip: rect(0, 0, 0, 0); white-space: nowrap; }
    .search-bar { display: flex; min-height: 50px; align-items: center; gap: 11px; margin: 0 0 12px; padding: 0 14px; border: 1px solid var(--line); border-radius: 13px; background: var(--surface); transition: border-color .2s ease, box-shadow .2s ease; }
    .search-bar:focus-within { border-color: #fc3f1d; box-shadow: 0 0 0 3px #fc3f1d12; }
    .search-bar svg { width: 19px; height: 19px; flex: 0 0 auto; fill: none; stroke: var(--text-muted); stroke-width: 1.8; stroke-linecap: round; }
    .search-bar input { width: 100%; min-width: 0; min-height: 48px; padding: 0; border: 0; outline: 0; background: transparent; color: var(--text); font: inherit; font-size: 14px; }
    .search-bar input::placeholder { color: var(--text-faint); }
    .search-hint { flex: 0 0 auto; color: var(--text-faint); font-size: 11px; }
    .table-settings { margin: 0 0 14px; overflow: hidden; border: 1px solid var(--line); border-radius: 14px; background: var(--surface); transition: border-color .2s ease, box-shadow .2s ease; }
    .table-settings[open] { border-color: #f1c3b8; box-shadow: 0 8px 22px #fc3f1d0c; }
    .settings-summary { display: flex; min-height: 62px; align-items: center; gap: 12px; padding: 10px 15px; list-style: none; cursor: pointer; transition: background-color .2s ease; }
    .settings-summary::-webkit-details-marker { display: none; }
    .settings-summary:hover { background: var(--surface-soft); }
    .settings-glyph { display: grid; width: 36px; height: 36px; flex: 0 0 auto; place-items: center; border: 1px solid var(--accent-border); border-radius: 11px; background: var(--accent-soft); color: var(--accent-strong); }
    .settings-glyph svg { width: 19px; height: 19px; fill: none; stroke: currentColor; stroke-width: 1.7; stroke-linecap: round; }
    .settings-glyph circle { fill: var(--surface); }
    .settings-copy { display: grid; gap: 2px; }
    .settings-copy strong { color: var(--text); font-size: 13px; font-weight: 700; }
    .settings-copy small { color: var(--text-muted); font-size: 11px; }
    .settings-summary-spacer { flex: 1; }
    .settings-summary .result-count { grid-column: auto; margin: 0; color: var(--text-muted); font-variant-numeric: tabular-nums; white-space: nowrap; }
    .settings-chevron { width: 9px; height: 9px; flex: 0 0 auto; margin: 0 4px 4px 7px; border-right: 1.5px solid var(--text-muted); border-bottom: 1.5px solid var(--text-muted); transform: rotate(45deg); transition: transform .22s ease, margin .22s ease; }
    .table-settings[open] .settings-chevron { margin-bottom: -4px; transform: rotate(225deg); }
    .table-settings[open] .table-tools { animation: settings-reveal .24s ease-out both; }
    .table-tools { display: grid; grid-template-columns: minmax(190px, 1fr) minmax(170px, 1fr) auto; align-items: end; gap: 12px; margin: 0; padding: 0 15px 15px; border-top: 1px solid var(--line-soft); background: var(--surface); }
    .table-control { display: grid; min-width: 0; gap: 6px; }
    .table-control > span { color: var(--text-muted); font-size: 11px; font-weight: 650; }
    .table-control input, .table-control select { width: 100%; min-height: 40px; padding: 0 12px; border: 1px solid var(--line-strong); border-radius: 9px; outline: none; background: var(--surface); color: var(--text); font: inherit; font-size: 13px; transition: border-color .2s ease, box-shadow .2s ease, background-color .2s ease; }
    .table-control input::placeholder { color: var(--text-faint); }
    .table-control input:focus, .table-control select:focus { border-color: #fc3f1d; box-shadow: 0 0 0 3px #fc3f1d1c; }
    .price-toggle { display: flex; min-height: 40px; align-items: center; gap: 9px; max-width: 225px; color: var(--text-secondary); font-size: 12px; line-height: 1.35; cursor: pointer; }
    .price-toggle input { width: 17px; height: 17px; flex: 0 0 auto; margin: 0; accent-color: #fc3f1d; cursor: pointer; }
    .result-count { grid-column: 1 / -1; margin: -2px 0 0; color: var(--text-faint); font-size: 11px; }
    .table-wrap { overflow-x: auto; border: 1px solid var(--line-soft); border-radius: 12px; }
    table { width: 100%; border-collapse: collapse; font-size: 13px; text-align: left; }
    th { padding: 13px; color: var(--text-muted); background: var(--surface-subtle); font-size: 11px; font-weight: 650; letter-spacing: .025em; white-space: nowrap; }
    td { padding: 14px 13px; border-top: 1px solid var(--line-soft); vertical-align: top; }
    tbody tr { transition: background-color .2s ease; animation: row-enter .42s ease both; }
    tbody tr:nth-child(2) { animation-delay: .05s; }
    tbody tr:nth-child(3) { animation-delay: .1s; }
    tbody tr:nth-child(4) { animation-delay: .15s; }
    tbody tr:nth-child(5) { animation-delay: .2s; }
    tbody tr:hover { background: var(--row-hover); }
    .badge { display: inline-block; padding: 5px 9px; border-radius: 8px; color: var(--accent-text); background: var(--accent-soft); font-size: 11px; font-weight: 700; white-space: nowrap; transition: background-color .2s ease, transform .2s ease; }
    tbody tr:hover .badge { transform: translateY(-1px); background: var(--accent-soft-hover); }
    .price { color: var(--accent-strong); font-weight: 750; white-space: nowrap; transition: color .2s ease; }
    .empty { padding: 28px; color: var(--text-faint); text-align: center; }
    .change-grid { display: grid; grid-template-columns: repeat(4, minmax(0, 1fr)); gap: 12px; }
    .change-grid > div { padding: 15px; border: 1px solid var(--warm-line); border-top: 2px solid #fc3f1d; border-radius: 12px; background: var(--warm-surface); animation: card-fade .5s ease both; transition: transform .22s ease, box-shadow .22s ease, background-color .22s ease; }
    .change-grid > div:nth-child(2) { animation-delay: .07s; }
    .change-grid > div:nth-child(3) { animation-delay: .14s; }
    .change-grid > div:nth-child(4) { animation-delay: .21s; }
    .change-grid > div:hover { transform: translateY(-4px); background: var(--warm-surface-hover); box-shadow: 0 9px 20px #fc3f1d16; }
    .change-grid strong { display: block; margin-top: 7px; color: var(--accent-strong); font-size: 23px; letter-spacing: -.03em; }
    .source-summary { margin: 17px 0 0; color: var(--text-secondary); font-size: 13px; }
    .compact { margin-top: 15px; }
    .note { border-color: var(--warm-line); border-left: 3px solid #fc3f1d; background: var(--surface); }
    .note h2 { font-size: 16px; }
    .note p { margin: 9px 0 0; color: var(--text-secondary); font-size: 13px; line-height: 1.6; }
    footer { margin-top: 20px; color: var(--text-faint); font-size: 12px; line-height: 1.55; }
    @keyframes page-enter { from { opacity: 0; transform: translateY(12px); } to { opacity: 1; transform: translateY(0); } }
    @keyframes fade-down { from { opacity: 0; transform: translateY(-8px); } to { opacity: 1; transform: translateY(0); } }
    @keyframes card-enter { from { opacity: 0; transform: translateY(15px) scale(.985); } to { opacity: 1; transform: translateY(0) scale(1); } }
    @keyframes card-fade { from { opacity: 0; } to { opacity: 1; } }
    @keyframes row-enter { from { opacity: 0; } to { opacity: 1; } }
    @keyframes accent-grow { from { transform: scaleX(.2); opacity: .4; } to { transform: scaleX(1); opacity: 1; } }
    @keyframes status-pulse { 0% { box-shadow: 0 0 0 0 #fc3f1d66; } 70%, 100% { box-shadow: 0 0 0 6px #fc3f1d00; } }
    @keyframes glow-drift { from { transform: translate3d(0, 0, 0) scale(.94); opacity: .72; } to { transform: translate3d(-16px, 12px, 0) scale(1.06); opacity: 1; } }
    @keyframes settings-reveal { from { opacity: 0; transform: translateY(-5px); } to { opacity: 1; transform: translateY(0); } }
    @keyframes menu-enter { from { opacity: 0; transform: translateY(-4px) scale(.98); } to { opacity: 1; transform: translateY(0) scale(1); } }
    @media (max-width: 760px) {
      .page { width: min(100% - 28px, 1240px); }
      .topbar { height: 62px; margin-bottom: 29px; }
      .snapshot-chip { padding: 7px 9px; font-size: 11px; }
      .summary, .change-grid { grid-template-columns: repeat(2, minmax(0, 1fr)); }
      .table-tools { grid-template-columns: 1fr; }
      .price-toggle { max-width: none; }
      .panel { padding: 17px; }
      .section-heading { display: block; }
      .muted { margin-top: 10px; text-align: left; }
    }
    @media (max-width: 520px) {
      .topbar { gap: 8px; }
      .brand-divider, .brand-section { display: none; }
      .theme-trigger { width: 112px; padding: 0 8px; font-size: 11px; }
      .snapshot-chip { gap: 6px; padding: 7px 8px; }
      .search-hint { display: none; }
      .settings-summary { gap: 8px; padding: 9px; }
      .settings-glyph { width: 32px; height: 32px; }
      .settings-copy small { display: none; }
      .settings-summary .result-count { display: none; }
    }
    @media print {
      :root { background: #fff; }
      .page { width: 100%; padding: 0; }
      .metric, .panel { box-shadow: none; break-inside: avoid; }
      tbody tr:hover { background: transparent; }
    }
    @media (prefers-reduced-motion: reduce) {
      *, *::before, *::after { scroll-behavior: auto !important; animation-duration: .01ms !important; animation-iteration-count: 1 !important; transition-duration: .01ms !important; }
    }
  </style>
</head>
<body>
  <main class="page">
    <nav class="topbar" aria-label="Навигация">
      <div class="brand"><span class="brand-mark" aria-hidden="true">Я</span><span>Цены</span></div>
      <span class="brand-divider" aria-hidden="true"></span>
      <span class="brand-section">Аналитика</span>
      <span class="topbar-spacer"></span>
      <div class="theme-picker" id="theme-picker">
        <button class="theme-trigger" id="theme-trigger" type="button" aria-haspopup="menu" aria-expanded="false" aria-controls="theme-menu">
          <span id="theme-current-label">Как в системе</span><span class="theme-trigger-chevron" aria-hidden="true"></span>
        </button>
        <div class="theme-menu" id="theme-menu" role="menu" aria-label="Тема оформления" hidden>
          <button class="theme-option" type="button" role="menuitemradio" aria-checked="true" data-theme-choice="system">Как в системе</button>
          <button class="theme-option" type="button" role="menuitemradio" aria-checked="false" data-theme-choice="light">Светлая</button>
          <button class="theme-option" type="button" role="menuitemradio" aria-checked="false" data-theme-choice="dark">Тёмная</button>
        </div>
      </div>
      <span class="snapshot-chip">Снимок #)HTML"
             << snapshot_id << R"HTML(</span>
    </nav>
    <header>
      <p class="eyebrow">Мониторинг предложений</p>
      <h1>Дашборд цен</h1>
      <p class="intro">Сводка по опубликованному снимку. Статистика показана отдельно для каждой группы услуги, единицы измерения, состава и типа цены.</p>
    </header>
)HTML";

        RenderSummary(html, snapshot_id, groups);
        RenderStatsTable(html, groups);
        if (diff.has_value()) {
            RenderDiff(html, *diff);
        }

        html << R"HTML(    <section class="panel note" aria-labelledby="limits-heading">
      <h2 id="limits-heading">Как читать показатели</h2>
      <p>Медиана и p25–p75 рассчитаны по значениям, включённым в соответствующую группу. Цены «от», диапазонные, условные и точные предложения разделены типом цены; нижняя граница цены «от» не является точной стоимостью услуги. Число компаний относится только к этой группе и не складывается между строками.</p>
      <p>Если страница недоступна или обработана с ошибкой, данные по ней отсутствуют в текущем снимке. Пустые показатели оставлены как «—»: неизвестные значения не считаются нулём.</p>
    </section>
    <footer>Источник статистики: агрегаты снимка и результаты проверки страниц. Для оценки полноты учитывайте состояния источников и состав каждой группы.</footer>
  </main>
  <script>
    (() => {
      const themePicker = document.getElementById("theme-picker");
      const themeTrigger = document.getElementById("theme-trigger");
      const themeMenu = document.getElementById("theme-menu");
      const themeLabel = document.getElementById("theme-current-label");
      const themeOptions = Array.from(document.querySelectorAll("[data-theme-choice]"));
      const supportedThemes = ["system", "light", "dark"];
      const themeLabels = { system: "Как в системе", light: "Светлая", dark: "Тёмная" };
      let selectedTheme = "system";
      try {
        const savedTheme = window.localStorage.getItem("price-dashboard-theme");
        if (supportedThemes.includes(savedTheme)) selectedTheme = savedTheme;
      } catch (error) {
        // Local file access may disable storage; the in-page menu still works.
      }
      function applyTheme(theme, persist) {
        selectedTheme = supportedThemes.includes(theme) ? theme : "system";
        document.documentElement.dataset.theme = selectedTheme;
        if (themeLabel) themeLabel.textContent = themeLabels[selectedTheme];
        themeOptions.forEach((option) => {
          option.setAttribute("aria-checked", String(option.dataset.themeChoice === selectedTheme));
        });
        if (persist) {
          try {
            window.localStorage.setItem("price-dashboard-theme", selectedTheme);
          } catch (error) {
            // Keep the selected theme for this page even if storage is unavailable.
          }
        }
      }
      function closeThemeMenu(returnFocus) {
        if (!themeMenu || !themeTrigger) return;
        themeMenu.hidden = true;
        themeTrigger.setAttribute("aria-expanded", "false");
        if (returnFocus) themeTrigger.focus();
      }
      applyTheme(selectedTheme, false);
      if (themePicker && themeTrigger && themeMenu) {
        themeTrigger.addEventListener("click", () => {
          const opening = themeMenu.hidden;
          themeMenu.hidden = !opening;
          themeTrigger.setAttribute("aria-expanded", String(opening));
          if (opening) {
            const selectedOption = themeOptions.find((option) => option.dataset.themeChoice === selectedTheme);
            if (selectedOption) selectedOption.focus();
          }
        });
        themeOptions.forEach((option) => {
          option.addEventListener("click", () => {
            applyTheme(option.dataset.themeChoice, true);
            closeThemeMenu(true);
          });
        });
        document.addEventListener("click", (event) => {
          if (!themePicker.contains(event.target)) closeThemeMenu(false);
        });
        document.addEventListener("keydown", (event) => {
          if (event.key === "Escape" && !themeMenu.hidden) closeThemeMenu(true);
          if ((event.key === "ArrowDown" || event.key === "ArrowUp") &&
              (event.target === themeTrigger || themeOptions.includes(event.target))) {
            event.preventDefault();
            const currentIndex = themeOptions.indexOf(event.target);
            const offset = event.key === "ArrowDown" ? 1 : -1;
            const nextIndex = currentIndex < 0
                ? (event.key === "ArrowDown" ? 0 : themeOptions.length - 1)
                : (currentIndex + offset + themeOptions.length) % themeOptions.length;
            if (themeMenu.hidden) {
              themeMenu.hidden = false;
              themeTrigger.setAttribute("aria-expanded", "true");
            }
            themeOptions[nextIndex].focus();
          }
        });
      }

      const body = document.getElementById("price-table-body");
      const search = document.getElementById("table-search");
      const sort = document.getElementById("table-sort");
      const type = document.getElementById("table-type");
      const includeNonExact = document.getElementById("include-non-exact");
      const count = document.getElementById("table-result-count");
      const emptyState = document.getElementById("table-empty-state");
      if (!body || !search || !sort || !type || !includeNonExact || !count || !emptyState) return;

      const rows = Array.from(body.querySelectorAll("tr[data-price-type]"));
      const originalOrder = new Map(rows.map((row, index) => [row, index]));

      function compareRows(left, right) {
        const mode = sort.value;
        if (mode === "original") return originalOrder.get(left) - originalOrder.get(right);

        const key = mode.startsWith("price-") ? "price" : mode.startsWith("companies-") ? "companies" : "offers";
        const direction = mode.endsWith("asc") ? 1 : -1;
        const leftMissing = left.dataset[key] === "";
        const rightMissing = right.dataset[key] === "";
        if (leftMissing !== rightMissing) return leftMissing ? 1 : -1;

        const difference = (Number(left.dataset[key]) - Number(right.dataset[key])) * direction;
        return difference || originalOrder.get(left) - originalOrder.get(right);
      }

      function updateTable() {
        const query = search.value.trim().toLocaleLowerCase();
        const selectedType = type.value;
        const visibleRows = rows.filter((row) => {
          const matchesQuery = row.textContent.toLocaleLowerCase().includes(query);
          const matchesType = selectedType === "all" || row.dataset.priceType === selectedType;
          const matchesExactToggle = includeNonExact.checked || row.dataset.exact === "true";
          return matchesQuery && matchesType && matchesExactToggle;
        });
        const visibleSet = new Set(visibleRows);

        rows.sort(compareRows).forEach((row) => {
          row.hidden = !visibleSet.has(row);
          body.appendChild(row);
        });

        emptyState.hidden = visibleRows.length !== 0;
        count.textContent = `Показано ${visibleRows.length} из ${rows.length} групп`;
      }

      search.addEventListener("input", updateTable);
      sort.addEventListener("change", updateTable);
      type.addEventListener("change", updateTable);
      includeNonExact.addEventListener("change", updateTable);
      updateTable();
    })();
  </script>
</body>
</html>
)HTML";
        return html.str();
    }

}  // namespace prices
