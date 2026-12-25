#include "modules/parser/parser.h"

#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace {

    int g_failures = 0;

    void Check(bool cond, const char* expr, int line) {
        if (!cond) {
            std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
            ++g_failures;
        }
    }

#define EXPECT_TRUE(x) Check((x), #x, __LINE__)
#define EXPECT_EQ(a, b) Check((a) == (b), #a " == " #b, __LINE__)

    prices::Source MakeSource() {
        return prices::Source{"src_1", "https://example.ru/price", "Москва", "TestGroup", "manual"};
    }

    const prices::RawOffer* FindOfferByOp(const std::vector<prices::RawOffer>& offers, const std::string& op_substr) {
        for (const auto& o : offers) {
            if (o.operation.find(op_substr) != std::string::npos) {
                return &o;
            }
        }
        return nullptr;
    }

    // 1. Диапазоны цен: 900 руб. – 1500 руб., 900 ₽ — 1 500 ₽, 900 руб. - 1500 руб.
    void TestCase1_PriceRangesSingleOffer() {
        const std::string html = R"(
    <html><body>
      <div class="card">
        <h3>Ремонт насоса</h3>
        <p>900 руб. – 1500 руб.</p>
      </div>
      <div class="card">
        <h3>Замена клапана</h3>
        <p>900 ₽ — 1 500 ₽</p>
      </div>
      <div class="card">
        <h3>Чистка фильтра</h3>
        <p>900 руб. - 1500 руб.</p>
      </div>
    </body></html>)";

        prices::Parser parser;
        auto res = parser.Parse(html, MakeSource(), 1);
        EXPECT_TRUE(res.has_value());
        if (!res) return;

        EXPECT_EQ(res->size(), static_cast<size_t>(3));

        const auto* o1 = FindOfferByOp(*res, "Ремонт насоса");
        EXPECT_TRUE(o1 != nullptr);
        if (o1) EXPECT_EQ(o1->price, std::string("900 руб. – 1500 руб."));

        const auto* o2 = FindOfferByOp(*res, "Замена клапана");
        EXPECT_TRUE(o2 != nullptr);
        if (o2) EXPECT_EQ(o2->price, std::string("900 ₽ — 1 500 ₽"));

        const auto* o3 = FindOfferByOp(*res, "Чистка фильтра");
        EXPECT_TRUE(o3 != nullptr);
        if (o3) EXPECT_EQ(o3->price, std::string("900 руб. - 1500 руб."));
    }

    // 2. Порядок колонок: сначала цена 2500, затем название «Удаление зуба»
    void TestCase2_PriceBeforeServiceNameInTable() {
        const std::string html = R"(
    <html><body>
      <table>
        <tr><th>Цена</th><th>Услуга</th></tr>
        <tr><td>2500</td><td>Удаление зуба</td></tr>
      </table>
    </body></html>)";

        prices::Parser parser;
        auto res = parser.Parse(html, MakeSource(), 2);
        EXPECT_TRUE(res.has_value());
        if (!res) return;

        EXPECT_EQ(res->size(), static_cast<size_t>(1));
        const auto* o = FindOfferByOp(*res, "Удаление зуба");
        EXPECT_TRUE(o != nullptr);
        if (o) {
            EXPECT_EQ(o->price, std::string("2500"));
            EXPECT_TRUE(o->operation.find("Удаление зуба") != std::string::npos);
        }
    }

    // 3. Дополнительные расходы: 2000 руб. + анестезия 500 руб.
    void TestCase3_AdditionalExpensesNotSeparateService() {
        const std::string html = R"(
    <html><body>
      <div class="service">
        <h3>Лечение кариеса</h3>
        <div class="cost">2000 руб. + анестезия 500 руб.</div>
      </div>
    </body></html>)";

        prices::Parser parser;
        auto res = parser.Parse(html, MakeSource(), 3);
        EXPECT_TRUE(res.has_value());
        if (!res) return;

        EXPECT_EQ(res->size(), static_cast<size_t>(1));
        const auto* o = FindOfferByOp(*res, "Лечение кариеса");
        EXPECT_TRUE(o != nullptr);
        if (o) {
            EXPECT_TRUE(o->price.find("2000 руб.") != std::string::npos);
            EXPECT_TRUE(o->conditions.find("анестезия отдельно") != std::string::npos);
        }
    }

    // 4. Раздельная стоимость работы и деталей: «Работа — 1500 руб.» и «Запчасти — 2000 руб.»
    void TestCase4_SeparateLaborAndPartsPrices() {
        const std::string html = R"(
    <html><body>
      <table>
        <tr><th>Услуга</th><th>Работа</th><th>Запчасти</th></tr>
        <tr><td>Замена ТЭНа</td><td>1500 руб.</td><td>2000 руб.</td></tr>
      </table>
    </body></html>)";

        prices::Parser parser;
        auto res = parser.Parse(html, MakeSource(), 4);
        EXPECT_TRUE(res.has_value());
        if (!res) return;

        EXPECT_EQ(res->size(), static_cast<size_t>(2));

        bool has_1500 = false;
        bool has_2000 = false;
        for (const auto& o : *res) {
            EXPECT_TRUE(o.operation.find("Замена ТЭНа") != std::string::npos);
            if (o.price == "1500 руб.") has_1500 = true;
            if (o.price == "2000 руб.") has_2000 = true;
        }
        EXPECT_TRUE(has_1500);
        EXPECT_TRUE(has_2000);
    }

    // 5. Сноски: «Диагностика — бесплатно*» и внизу «При отказе от ремонта — 400 руб.»
    void TestCase5_FootnotesConditionNotSeparateOffer() {
        const std::string html = R"(
    <html><body>
      <h3>Диагностика — бесплатно*</h3>
      <p class="footnote">*При отказе от ремонта — 400 руб.</p>
    </body></html>)";

        prices::Parser parser;
        auto res = parser.Parse(html, MakeSource(), 5);
        EXPECT_TRUE(res.has_value());
        if (!res) return;

        EXPECT_EQ(res->size(), static_cast<size_t>(1));
        const auto* o = FindOfferByOp(*res, "Диагностика");
        EXPECT_TRUE(o != nullptr);
        if (o) {
            EXPECT_TRUE(o->price.find("бесплатно") != std::string::npos);
            EXPECT_TRUE(o->conditions.find("при отказе от ремонта") != std::string::npos);
        }
    }

    // 6. Валюта перед суммой: ₽ 1500
    void TestCase6_CurrencyBeforeAmountNotInTitle() {
        const std::string html = R"(
    <html><body>
      <h3>Установка пломбы</h3>
      <div class="price">₽ 1500</div>
    </body></html>)";

        prices::Parser parser;
        auto res = parser.Parse(html, MakeSource(), 6);
        EXPECT_TRUE(res.has_value());
        if (!res) return;

        EXPECT_EQ(res->size(), static_cast<size_t>(1));
        const auto* o = FindOfferByOp(*res, "Установка пломбы");
        EXPECT_TRUE(o != nullptr);
        if (o) {
            EXPECT_TRUE(o->operation.find("₽") == std::string::npos);
            EXPECT_EQ(o->operation, std::string("Установка пломбы"));
            EXPECT_TRUE(o->price.find("1500") != std::string::npos);
        }
    }

    // 7. Кнопки на странице: «Вызвать мастера» не становится названием
    void TestCase7_ButtonsNotBecomeServiceName() {
        const std::string html = R"(
    <html><body>
      <div class="block">
        <h3>Ремонт стиральной машины</h3>
        <span class="price">2500 ₽</span>
        <button class="btn">Вызвать мастера</button>
      </div>
    </body></html>)";

        prices::Parser parser;
        auto res = parser.Parse(html, MakeSource(), 7);
        EXPECT_TRUE(res.has_value());
        if (!res) return;

        EXPECT_EQ(res->size(), static_cast<size_t>(1));
        const auto* o = FindOfferByOp(*res, "Ремонт стиральной машины");
        EXPECT_TRUE(o != nullptr);
        if (o) {
            EXPECT_EQ(o->operation, std::string("Ремонт стиральной машины"));
            EXPECT_TRUE(o->operation.find("Вызвать мастера") == std::string::npos);
        }
    }

    // 8. Дробные цены и разделители тысяч точкой
    void TestCase8_FractionalPricesAndDots() {
        const std::string html = R"(
    <html><body>
      <div class="row">Замена прокладки — 1 500,50 руб.</div>
      <div class="row">Герметизация — 99.5 ₽</div>
      <div class="row">Пайка контактов — 9.700 ₽</div>
    </body></html>)";

        prices::Parser parser;
        auto res = parser.Parse(html, MakeSource(), 8);
        EXPECT_TRUE(res.has_value());
        if (!res) return;

        EXPECT_EQ(res->size(), static_cast<size_t>(3));
        const auto* o1 = FindOfferByOp(*res, "Замена прокладки");
        EXPECT_TRUE(o1 != nullptr);
        if (o1) EXPECT_EQ(o1->price, std::string("1 500,50 руб."));

        const auto* o2 = FindOfferByOp(*res, "Герметизация");
        EXPECT_TRUE(o2 != nullptr);
        if (o2) EXPECT_EQ(o2->price, std::string("99.5 ₽"));

        const auto* o3 = FindOfferByOp(*res, "Пайка контактов");
        EXPECT_TRUE(o3 != nullptr);
        if (o3) EXPECT_EQ(o3->price, std::string("9.700 ₽"));
    }

    // 9. Единицы измерения (/км, /час, /шт.) и разные единицы при одинаковой цене
    void TestCase9_UnitsPreservedAndUnique() {
        const std::string html = R"(
    <html><body>
      <div class="item">Выезд мастера — 50 ₽/км</div>
      <div class="item">Работа специалиста — 1 500 руб./час</div>
      <div class="item">Расходник — 300 ₽/шт.</div>
      <div class="item">Аренда — 1 500 ₽/час</div>
      <div class="item">Аренда — 1 500 ₽/шт.</div>
    </body></html>)";

        prices::Parser parser;
        auto res = parser.Parse(html, MakeSource(), 9);
        EXPECT_TRUE(res.has_value());
        if (!res) return;

        EXPECT_EQ(res->size(), static_cast<size_t>(5));
        const auto* o1 = FindOfferByOp(*res, "Выезд мастера");
        EXPECT_TRUE(o1 != nullptr);
        if (o1) EXPECT_EQ(o1->unit, std::string("1 км"));

        const auto* o2 = FindOfferByOp(*res, "Работа специалиста");
        EXPECT_TRUE(o2 != nullptr);
        if (o2) EXPECT_EQ(o2->unit, std::string("1 час"));

        const auto* o3 = FindOfferByOp(*res, "Расходник");
        EXPECT_TRUE(o3 != nullptr);
        if (o3) EXPECT_EQ(o3->unit, std::string("1 шт."));

        int rent_count = 0;
        bool has_hour = false;
        bool has_pcs = false;
        for (const auto& o : *res) {
            if (o.operation.find("Аренда") != std::string::npos) {
                ++rent_count;
                if (o.unit == "1 час") has_hour = true;
                if (o.unit == "1 шт.") has_pcs = true;
            }
        }
        EXPECT_EQ(rent_count, 2);
        EXPECT_TRUE(has_hour && has_pcs);
    }

    // 10. Табличные цены без валюты, прочерки «—» и «по запросу», игнор неценовых колонок
    void TestCase10_TablePricesAndMissingDash() {
        const std::string html = R"(
    <html><body>
      <table>
        <tr>
          <th>№</th>
          <th>Наименование</th>
          <th>Срок</th>
          <th>Гарантия</th>
          <th>Цена</th>
        </tr>
        <tr><td>1</td><td>Замена мотора</td><td>2 дн</td><td>12 мес</td><td>2000</td></tr>
        <tr><td>2</td><td>Замена винта</td><td>1 дн</td><td>6 мес</td><td>50</td></tr>
        <tr><td>3</td><td>Осмотр</td><td>1 дн</td><td>0 мес</td><td>0</td></tr>
        <tr><td>4</td><td>Эксклюзивный узел</td><td>5 дн</td><td>12 мес</td><td>—</td></tr>
        <tr><td>5</td><td>Сложный ремонт</td><td>7 дн</td><td>12 мес</td><td>по запросу</td></tr>
      </table>
    </body></html>)";

        prices::Parser parser;
        auto res = parser.Parse(html, MakeSource(), 10);
        EXPECT_TRUE(res.has_value());
        if (!res) return;

        EXPECT_EQ(res->size(), static_cast<size_t>(5));
        const auto* o1 = FindOfferByOp(*res, "Замена мотора");
        EXPECT_TRUE(o1 != nullptr);
        if (o1) EXPECT_EQ(o1->price, std::string("2000"));

        const auto* o2 = FindOfferByOp(*res, "Замена винта");
        EXPECT_TRUE(o2 != nullptr);
        if (o2) EXPECT_EQ(o2->price, std::string("50"));

        const auto* o3 = FindOfferByOp(*res, "Осмотр");
        EXPECT_TRUE(o3 != nullptr);
        if (o3) EXPECT_EQ(o3->price, std::string("0"));

        const auto* o4 = FindOfferByOp(*res, "Эксклюзивный узел");
        EXPECT_TRUE(o4 != nullptr);
        if (o4) EXPECT_EQ(o4->price, std::string("—"));

        const auto* o5 = FindOfferByOp(*res, "Сложный ремонт");
        EXPECT_TRUE(o5 != nullptr);
        if (o5) EXPECT_EQ(o5->price, std::string("по запросу"));
    }

    // 11. Нулевая цена с условием согласия на ремонт
    void TestCase11_ZeroPriceWithAgreementCondition() {
        const std::string html = R"(
    <html><body>
      <h3>Диагностика кофемашины</h3>
      <p>0 руб. при согласии на ремонт (в случае отказа — 500 руб.)</p>
    </body></html>)";

        prices::Parser parser;
        auto res = parser.Parse(html, MakeSource(), 11);
        EXPECT_TRUE(res.has_value());
        if (!res) return;

        EXPECT_EQ(res->size(), static_cast<size_t>(1));
        const auto* o = FindOfferByOp(*res, "Диагностика");
        EXPECT_TRUE(o != nullptr);
        if (o) {
            EXPECT_TRUE(o->price.find("0 руб.") != std::string::npos);
            EXPECT_TRUE(o->conditions.find("при согласии на ремонт") != std::string::npos || o->conditions.find("при отказе от ремонта") != std::string::npos);
        }
    }

    // 12. Технические характеристики (л, об/мин, Вт) не принимаются за цены
    void TestCase12_TechnicalUnitsAndSpecificationsNotPrices() {
        const std::string html = R"(
    <html><body>
      <div class="item">
        <h3>Ремонт стиральной машины (бак 50 л, 1500 об/мин, мощность 2000 Вт)</h3>
        <p>Ремонт от 1200 ₽</p>
      </div>
    </body></html>)";

        prices::Parser parser;
        auto res = parser.Parse(html, MakeSource(), 12);
        EXPECT_TRUE(res.has_value());
        if (!res) return;

        EXPECT_EQ(res->size(), static_cast<size_t>(1));
        const auto* o = FindOfferByOp(*res, "Ремонт стиральной машины");
        EXPECT_TRUE(o != nullptr);
        if (o) EXPECT_EQ(o->price, std::string("от 1200 ₽"));
    }

    // 13. Номера телефонов и проценты скидок не распознаются как услуги
    void TestCase13_PercentageDiscountsAndPhoneNumbersIgnored() {
        const std::string html = R"(
    <html><body>
      <p>Контакты: +7 (495) 123-45-67, тел: 8-800-200-00-00</p>
      <h3>Замена клавиатуры</h3>
      <div class="price">Скидка -20%! Всего 2500 руб.</div>
    </body></html>)";

        prices::Parser parser;
        auto res = parser.Parse(html, MakeSource(), 13);
        EXPECT_TRUE(res.has_value());
        if (!res) return;

        EXPECT_EQ(res->size(), static_cast<size_t>(1));
        const auto* o = FindOfferByOp(*res, "Замена клавиатуры");
        EXPECT_TRUE(o != nullptr);
        if (o) EXPECT_EQ(o->price, std::string("2500 руб."));
    }

    // 14. Списки определений <dl>, <dt>, <dd>
    void TestCase14_DefinitionListsDL_DT_DD() {
        const std::string html = R"(
    <html><body>
      <dl>
        <dt>Установка смесителя</dt>
        <dd>1500 руб.</dd>
        <dt>Демонтаж раковины</dt>
        <dd>800 руб.</dd>
      </dl>
    </body></html>)";

        prices::Parser parser;
        auto res = parser.Parse(html, MakeSource(), 14);
        EXPECT_TRUE(res.has_value());
        if (!res) return;

        EXPECT_EQ(res->size(), static_cast<size_t>(2));
        const auto* o1 = FindOfferByOp(*res, "Установка смесителя");
        EXPECT_TRUE(o1 != nullptr);
        if (o1) EXPECT_EQ(o1->price, std::string("1500 руб."));

        const auto* o2 = FindOfferByOp(*res, "Демонтаж раковины");
        EXPECT_TRUE(o2 != nullptr);
        if (o2) EXPECT_EQ(o2->price, std::string("800 руб."));
    }

    // 15. Диапазон с одновременным указанием единицы измерения
    void TestCase15_RangeWithUnitTogether() {
        const std::string html = R"(
    <html><body>
      <p>Аренда автовышки — от 1 500 до 2 500 руб./час</p>
    </body></html>)";

        prices::Parser parser;
        auto res = parser.Parse(html, MakeSource(), 15);
        EXPECT_TRUE(res.has_value());
        if (!res) return;

        EXPECT_EQ(res->size(), static_cast<size_t>(1));
        const auto* o = FindOfferByOp(*res, "Аренда автовышки");
        EXPECT_TRUE(o != nullptr);
        if (o) {
            EXPECT_EQ(o->price, std::string("от 1 500 до 2 500 руб."));
            EXPECT_EQ(o->unit, std::string("1 час"));
        }
    }

    // 16. Сложные названия со скобками, кавычками и латиницей
    void TestCase16_ServiceWithQuotesBracketsModelNames() {
        const std::string html = R"(
    <html><body>
      <h3>Ремонт УФ-лампы «SUN-5 Plus» (48W)</h3>
      <p>950 ₽</p>
    </body></html>)";

        prices::Parser parser;
        auto res = parser.Parse(html, MakeSource(), 16);
        EXPECT_TRUE(res.has_value());
        if (!res) return;

        EXPECT_EQ(res->size(), static_cast<size_t>(1));
        const auto* o = FindOfferByOp(*res, "SUN-5 Plus");
        EXPECT_TRUE(o != nullptr);
        if (o) {
            EXPECT_EQ(o->price, std::string("950 ₽"));
            EXPECT_TRUE(o->operation.find("«SUN-5 Plus» (48W)") != std::string::npos);
        }
    }

    // 17. Теги верхнего регистра и HTML-сущности в коде
    void TestCase17_UppercaseTagsAndHtmlEntities() {
        const std::string html = R"(
    <HTML><BODY>
      <TABLE>
        <TR><TD>Замена батарейки</TD><TD>300&#8381;</TD></TR>
      </TABLE>
    </BODY></HTML>)";

        prices::Parser parser;
        auto res = parser.Parse(html, MakeSource(), 17);
        EXPECT_TRUE(res.has_value());
        if (!res) return;

        EXPECT_EQ(res->size(), static_cast<size_t>(1));
        const auto* o = FindOfferByOp(*res, "Замена батарейки");
        EXPECT_TRUE(o != nullptr);
        if (o) EXPECT_TRUE(o->price == "300 ₽" || o->price == "300₽");
    }

    // 18. Категорийные строки-заголовки внутри таблиц (colspan)
    void TestCase18_TableCategoryHeadersPreserved() {
        const std::string html = R"(
    <html><body>
      <table>
        <tr><th colspan="2">Холодильное оборудование</th></tr>
        <tr><td>Заправка фреоном</td><td>2500 руб.</td></tr>
      </table>
    </body></html>)";

        prices::Parser parser;
        auto res = parser.Parse(html, MakeSource(), 18);
        EXPECT_TRUE(res.has_value());
        if (!res) return;

        EXPECT_EQ(res->size(), static_cast<size_t>(1));
        const auto* o = FindOfferByOp(*res, "Заправка фреоном");
        EXPECT_TRUE(o != nullptr);
        if (o) EXPECT_EQ(o->price, std::string("2500 руб."));
    }

    // 19. Дефекты вёрстки (незакрытые кавычки, операторы < внутри скриптов)
    void TestCase19_MaliciousOrCorruptedHtml() {
        const std::string html = R"(
    <html><body>
      <section " >
        <h3>Чистка ультразвуком</h3>
        <div>3200 ₽</div>
      </section>
      <script>for (var i = 0; i < 10; ++i) {}</script>
    </body></html>)";

        prices::Parser parser;
        auto res = parser.Parse(html, MakeSource(), 19);
        EXPECT_TRUE(res.has_value());
        if (!res) return;

        EXPECT_EQ(res->size(), static_cast<size_t>(1));
        const auto* o = FindOfferByOp(*res, "Чистка ультразвуком");
        EXPECT_TRUE(o != nullptr);
        if (o) EXPECT_EQ(o->price, std::string("3200 ₽"));
    }

    // 20. Страницы ошибок и блокировок (404, 403, Cloudflare) возвращают std::nullopt
    void TestCase20_BlockedPagesReturnNullopt() {
        prices::Parser parser;
        const std::string html_404 = "<html><head><title>404 Not Found</title></head><body><h1>404 Страница не найдена</h1></body></html>";
        const std::string html_403 = "<html><head><title>Access Denied</title></head><body><h1>403 Forbidden</h1></body></html>";
        const std::string html_cf = "<html><head><title>Just a moment...</title></head><body>Cloudflare protection</body></html>";

        EXPECT_TRUE(!parser.Parse(html_404, MakeSource(), 20).has_value());
        EXPECT_TRUE(!parser.Parse(html_403, MakeSource(), 21).has_value());
        EXPECT_TRUE(!parser.Parse(html_cf, MakeSource(), 22).has_value());
    }

}  // namespace

int main() {
    TestCase1_PriceRangesSingleOffer();
    TestCase2_PriceBeforeServiceNameInTable();
    TestCase3_AdditionalExpensesNotSeparateService();
    TestCase4_SeparateLaborAndPartsPrices();
    TestCase5_FootnotesConditionNotSeparateOffer();
    TestCase6_CurrencyBeforeAmountNotInTitle();
    TestCase7_ButtonsNotBecomeServiceName();
    TestCase8_FractionalPricesAndDots();
    TestCase9_UnitsPreservedAndUnique();
    TestCase10_TablePricesAndMissingDash();
    TestCase11_ZeroPriceWithAgreementCondition();
    TestCase12_TechnicalUnitsAndSpecificationsNotPrices();
    TestCase13_PercentageDiscountsAndPhoneNumbersIgnored();
    TestCase14_DefinitionListsDL_DT_DD();
    TestCase15_RangeWithUnitTogether();
    TestCase16_ServiceWithQuotesBracketsModelNames();
    TestCase17_UppercaseTagsAndHtmlEntities();
    TestCase18_TableCategoryHeadersPreserved();
    TestCase19_MaliciousOrCorruptedHtml();
    TestCase20_BlockedPagesReturnNullopt();

    if (g_failures > 0) {
        std::cerr << "Parser tests failed: " << g_failures << "\n";
        return EXIT_FAILURE;
    }
    std::cout << "All 20 parser tests passed successfully!\n";
    return EXIT_SUCCESS;
}