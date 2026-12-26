#pragma once

#include <cctype>
#include <string>
#include <string_view>

namespace prices {

    // Keep digits, signs and punctuation intact for the numeric parsers.
    inline std::string NormalizeText(std::string_view input) {
        std::string result;
        result.reserve(input.size());
        bool space = false;
        while (!input.empty()) {
            const auto byte = static_cast<unsigned char>(input.front());
            if (std::isspace(byte) || input.starts_with("\u00a0") || input.starts_with("\u202f") || input.starts_with("\u2009")) {
                std::size_t length = 1;
                if (byte == 0xc2) length = 2;
                if (byte == 0xe2) length = 3;
                input.remove_prefix(length);
                space = !result.empty();
                continue;
            }
            if (space) {
                result += ' ';
                space = false;
            }

            if (input.starts_with("–") || input.starts_with("—") || input.starts_with("−")) {
                result += '-';
                input.remove_prefix(3);
            } else if (input.starts_with("ё") || input.starts_with("Ё")) {
                result += "е";
                input.remove_prefix(2);
            } else if (byte == 0xd0 && input.size() >= 2 && input.substr(0, 2) >= "А" && input.substr(0, 2) <= "Я") {
                // In UTF-8 the lowercase Russian alphabet spans two lead bytes.
                const auto second = static_cast<unsigned char>(input[1]);
                result += static_cast<char>(second < 0xa0 ? 0xd0 : 0xd1);
                result += static_cast<char>(second < 0xa0 ? second + 32 : second - 32);
                input.remove_prefix(2);
            } else {
                result += static_cast<char>(std::tolower(byte));
                input.remove_prefix(1);
            }
        }
        return result;
    }

}  // namespace prices
