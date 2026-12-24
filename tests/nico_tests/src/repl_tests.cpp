#include <optional>
#include <sstream>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "nico_core/driver/repl.h"
#include "nico_core/shared/status.h"
#include "nico_tests/utils/test_utils.h"

using nico::Status;

struct REPLAssertion {
    std::string_view input;
    std::optional<std::string_view> expected_output = std::nullopt;
    Status expected_status = Status::OK;
};

void run_repl_test(std::vector<REPLAssertion> assertions) {
    std::stringstream input_stream;

    nico::REPL repl(input_stream);
    repl.set_show_repl_messages(false);

    for (const auto& assertion : assertions) {
        input_stream << assertion.input << '\n';

        Status status = Status::OK;
        auto captured = nico::StreamCapture::capture([&] {
            status = repl.run_repl_iteration();
        });
        REQUIRE(!captured.was_exception_thrown);

        CHECK(status == assertion.expected_status);

        if (assertion.expected_output.has_value()) {
            CHECK(
                captured.cout_output ==
                std::string(*assertion.expected_output) + "\n"
            );
            // The code generator adds an extra newline after the output in REPL
            // mode.
        }
    }
}

TEST_CASE("REPL basic commands", "[repl]") {
    SECTION("Exit command") {
        run_repl_test({{":exit", std::nullopt, Status::Terminating}});
    }
}

TEST_CASE("REPL print statements", "[repl]") {
    SECTION("Print hello world") {
        run_repl_test({{"printout \"Hello, World!\"", "Hello, World!"}});
    }

    SECTION("Print hello and goodbye") {
        run_repl_test(
            {{"printout \"Hello, World!\"", "Hello, World!"},
             {"printout \"Goodbye, World!\"", "Goodbye, World!"}}
        );
    }
}
