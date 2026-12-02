#include "nico_core/shared/utils.h"

#include <cctype>
#include <iostream>

namespace nico {

[[noreturn]] void
panic(std::string_view message, std::source_location location) {
    std::cerr << "PANIC: " << message << "\n"
              << "  at " << location.file_name() << ':' << location.line()
              << ':' << location.column() << "\n"
              << "  in `" << location.function_name() << "`\n"
              << std::endl;
    std::abort();
}

std::vector<std::string_view>
break_message(std::string_view message, size_t max_length) {
    if (max_length < 10) {
        max_length = 10;
    }

    std::vector<std::string_view> broken_lines;

    // Split the message into lines based on '\n'.
    size_t start = 0;
    while (start < message.size()) {
        size_t newline_pos = message.find('\n', start);
        size_t line_end = (newline_pos == std::string_view::npos)
                              ? message.size()
                              : newline_pos;
        std::string_view line = message.substr(start, line_end - start);

        // Break the line into chunks based on max_length.
        while (line.size() > max_length) {
            size_t break_pos = line.rfind(' ', max_length);
            if (break_pos == std::string_view::npos || break_pos == 0) {
                // No space found, force break at max_length.
                break_pos = max_length;
                broken_lines.push_back(line.substr(0, break_pos));
                line = line.substr(
                    break_pos
                ); // Do not skip space (there is no space).
                continue;
            }
            broken_lines.push_back(line.substr(0, break_pos));
            line = line.substr(break_pos + 1); // Skip the space.
        }

        // Add the remaining part of the line.
        broken_lines.push_back(line);

        // Move to the next line.
        start = line_end + 1;
    }

    return broken_lines;
}

std::string remove_empty_lines(const std::string_view input) {
    std::string output;
    output.reserve(input.size());

    size_t start = 0;
    while (start <= input.size()) {
        size_t end = input.find('\n', start);
        if (end == std::string_view::npos) {
            end = input.size();
        }

        std::string_view line = input.substr(start, end - start);
        bool is_empty = true;
        for (unsigned char ch : line) {
            if (!std::isspace(ch)) {
                is_empty = false;
                break;
            }
        }

        if (!is_empty) {
            if (!output.empty()) {
                output.push_back('\n');
            }
            output.append(line);
        }

        if (end == input.size()) {
            break;
        }

        start = end + 1;
    }

    return output;
}

std::string string_to_identifier(const std::string_view input) {
    if (input.empty()) {
        return "_";
    }

    const bool starts_with_number = input[0] >= '0' && input[0] <= '9';
    std::string output;
    output.reserve(input.size() + starts_with_number);

    if (starts_with_number) {
        output.push_back('_');
    }

    for (const char ch : input) {
        const bool is_letter =
            (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
        const bool is_number = ch >= '0' && ch <= '9';
        output.push_back(is_letter || is_number || ch == '_' ? ch : '_');
    }

    return output;
}

} // namespace nico
