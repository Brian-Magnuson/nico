#include <optional>
#include <sstream>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "nico_core/driver/repl.h"
#include "nico_core/shared/status.h"
#include "nico_tests/utils/test_utils.h"

using nico::Status;

/**
 * @brief A struct representing a single REPL assertion, consisting of an input
 * string, an optional expected output string, and an expected status.
 *
 */
struct REPLAssertion {
    // The input string to be provided to the REPL.
    std::string_view input;
    // The expected output string from the REPL. If not provided, the output
    // will not be checked.
    std::optional<std::string_view> expected_output = std::nullopt;
    // The expected status after running the REPL iteration. Defaults to
    // Status::OK.
    Status expected_status = Status::OK;
};

/**
 * @brief Runs a REPL test with the given assertions.
 *
 * Each assertion consists of an input string, an optional expected output
 * string, and an expected status. The REPL will be run with each input string
 * in order, and the output and status will be checked against the expected
 * values.
 *
 * @param assertions A list of REPL assertions to run.
 */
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

    SECTION("Reset command") {
        run_repl_test({{":reset", std::nullopt, Status::OK}});
    }

    SECTION("Reset command resets state") {
        run_repl_test(
            {{"let x = 42"},
             {"x", "42"},
             {":reset"},
             {"x", std::nullopt, Status::ErrorRecoverable}}
        );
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

TEST_CASE("REPL printable expressions", "[repl]") {
    SECTION("Print int") {
        run_repl_test({{"42", "42"}});
    }

    SECTION("Print float") {
        run_repl_test({{"3.14", "3.14"}});
    }

    SECTION("Print bool") {
        run_repl_test({{"true", "true"}, {"false", "false"}});
    }

    SECTION("Print string") {
        run_repl_test({{"\"Hello, World!\"", "Hello, World!"}});
    }

    SECTION("Print tuple") {
        run_repl_test({{"(1, 2, 3)", "(1, 2, 3)"}});
    }

    SECTION("Print binary expressions") {
        run_repl_test({{"1 + 2 * 3", "7"}});
    }

    SECTION("Print unary expressions") {
        run_repl_test({{"-42", "-42"}, {"!true", "false"}});
    }
}

TEST_CASE("REPL let variable statements", "[repl]") {
    SECTION("Let variable and print it") {
        run_repl_test({{"let x = 1"}, {"x", "1"}});
    }

    SECTION("Using variable before declaration") {
        run_repl_test(
            {{"x", std::nullopt, Status::ErrorRecoverable},
             {"let x = 1"},
             {"x", "1"}}
        );
    }
}
