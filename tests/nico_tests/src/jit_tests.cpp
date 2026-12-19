#include <iostream>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <llvm/Support/Error.h>

#include "nico_core/backend/jit.h"
#include "nico_core/frontend/frontend.h"
#include "nico_core/frontend/utils/frontend_context.h"
#include "nico_core/shared/compile_mode.h"
#include "nico_core/shared/diagnostics.h"
#include "nico_core/shared/error_code.h"
#include "nico_core/shared/status.h"

#include "nico_tests/config.h"
#include "nico_tests/utils/test_utils.h"

using nico::Err;

/**
 * @brief An options struct for configuring JIT tests. This allows for more
 * flexible and comprehensive testing of various JIT behaviors, including
 * expected outputs, error codes, panics, and more.
 */
struct JITTestOptions {
    // The expected output of the JIT, if any. If not provided, the output will
    // not be checked.
    std::optional<std::string_view> expected_output = std::nullopt;
    // The expected error code to be logged, if any. This is not the same as a
    // panic. If provided, the first error code logged will be checked against
    // this value.
    std::optional<Err> expected_error_code = std::nullopt;
    // Whether to expect the JIT to panic. If true, the code generator will be
    // set to panic recoverable mode to avoid a signal termination. Defaults to
    // false.
    bool expect_panic = false;
    // The static library paths to load into the JIT. Defaults to an empty
    // vector.
    std::vector<std::string_view> static_library_paths = {};
    // Whether to print the symbol tree before code generation. Defaults to
    // false.
    bool print_symbol_tree = false;
    // Whether to print the generated IR before verification. Defaults to false.
    bool print_ir = false;
    // Whether to print the stderr output of the JIT. Defaults to false.
    bool print_stderr_output = false;
};

/**
 * @brief Runs a JIT test with the given source code and options.
 *
 * Depending on the options provided, this function will check the expected
 * output, error codes, panics, and other behaviors of the JIT.
 * See the JITTestOptions struct for more details on the available options and
 * their effects.
 *
 * @param source The source code to compile and run in the JIT.
 * @param options The options for the JIT test, including expected output,
 * expected error codes, whether to expect a panic, and other settings.
 */
void run_jit_test(
    std::string_view source, JITTestOptions options = JITTestOptions()
) {
    nico::Diagnostics::inst().reset();

    auto file = nico::make_test_code_file(source);

    // Note: When captured_streams is used, the error message will appear in the
    // cerr string.
    nico::Diagnostics::inst().set_printing_enabled(true);

    nico::Frontend frontend;
    if (options.expect_panic) {
        // If we expect to panic, enable panic recovery to avoid
        // terminating the program.
        frontend.set_panic_recoverable(true);
    }

    frontend.set_ir_printing_enabled(options.print_ir);

    auto context = nico::FrontendContext::create(file, nico::CompileMode::JIT);
    frontend.compile(context);
    REQUIRE(IS_VARIANT(context->status, nico::Status::Ok));

    if (options.print_symbol_tree) {
        std::cout << "Symbol tree before code generation:\n"
                  << context->symbol_tree->to_tree_string() << "\n";
    }

    auto jit = std::make_unique<nico::SimpleJIT>();

    auto jit_err = jit->add_module_and_context(std::move(context->mod_ctx));
    if (jit_err) {
        std::string err_msg = "Failed to add module and context to JIT: " +
                              llvm::toString(std::move(jit_err));
        FAIL(err_msg);
        return;
    }

    if (!options.static_library_paths.empty()) {
        for (const auto& lib_path : options.static_library_paths) {
            auto err = jit->add_static_library(std::filesystem::path(lib_path));
            REQUIRE(!err);
        }
    }

    std::optional<llvm::Expected<int>> return_code_or_err;
    auto [out, err, was_exception_thrown] = nico::StreamCapture::capture([&]() {
        return_code_or_err =
            jit->run_main_func(0, nullptr, context->main_fn_name);
    });

    // The JIT should not throw exceptions.
    CHECK(!was_exception_thrown);

    if (options.print_stderr_output) {
        if (err.empty()) {
            std::cerr << "JIT had no err output to print.\n";
        }
        else {
            std::cerr << "JIT err output:\n" << err;
        }
    }

    if (options.expected_error_code.has_value()) {
        auto errors_logged = nico::Diagnostics::inst().get_errors();
        REQUIRE(!errors_logged.empty());
        CHECK(errors_logged[0] == *options.expected_error_code);
    }
    else {
        REQUIRE(return_code_or_err.has_value());
        if (auto run_err = return_code_or_err->takeError()) {
            std::string err_msg =
                "JIT execution failed: " + llvm::toString(std::move(run_err));
            if (!err.empty()) {
                err_msg += "\nJIT stderr output:\n" + err;
            }
            FAIL(err_msg);
        }
        if (options.expect_panic) {
            CHECK(
                return_code_or_err.value().get() ==
                nico::config::nico_panic_exit_code
            );
        }
    }

    // Normal output.
    if (options.expected_output) {
        REQUIRE(return_code_or_err.value()); // JIT did not error.
        CHECK(out == *options.expected_output);
    }

    jit->reset();
}

/**
 * @brief Runs a simple JIT test with the given source code and expected output.
 *
 * This function is only for checking the expected output of the JIT. For all
 * other checks, use the overload that accepts JITTestOptions.
 *
 * @param source The source code to compile and run in the JIT.
 * @param expected_output The expected output of the JIT. If the output does not
 * match, the test will fail.
 */
void run_jit_test(
    std::string_view source, std::optional<std::string_view> expected_output
) {
    JITTestOptions options;
    options.expected_output = expected_output;
    run_jit_test(source, options);
}

TEST_CASE("JIT print statements", "[jit]") {
    SECTION("Print hello world 1") {
        run_jit_test(
            R"(printout "Hello, World!")",
            JITTestOptions{.expected_output = "Hello, World!"}
        );
    }

    SECTION("Print hello world 2") {
        run_jit_test(
            R"(printout "Hello, World!" printout "Goodbye, World!")",
            "Hello, World!Goodbye, World!"
        );
    }

    SECTION("Print hello world 3") {
        run_jit_test(
            R"(printout "Hello, World!\n" printout "Goodbye, World!")",
            "Hello, World!\nGoodbye, World!"
        );
    }

    SECTION("Print hello world 4") {
        run_jit_test(R"(printout "Hello", ", World!")", "Hello, World!");
    }
}

TEST_CASE("JIT panic statements", "[jit]") {
    SECTION("Panic statement 1") {
        run_jit_test("panic", {.expect_panic = true});
    }

    SECTION("Panic statement 2") {
        run_jit_test(
            R"(panic with "This is a panic message.")",
            {.expect_panic = true}
        );
    }

    SECTION("Panic statement 3") {
        run_jit_test(
            R"(panic with "This is a panic message with a number: ", 42)",
            {.expect_panic = true}
        );
    }

    SECTION("Panic within panic") {
        run_jit_test(
            R"(
            let x = [1, 2, 3]
            panic with x[3]
            )",
            {.expect_panic = true}
        );
    }
}

TEST_CASE("JIT let statements", "[jit]") {
    SECTION("Basic variable reference") {
        run_jit_test(R"(let x = 5 printout x)", "5");
    }
}

TEST_CASE("JIT integer operators", "[jit]") {
    SECTION("Unary minus") {
        run_jit_test(R"(let x = -5 printout x, ",", -x)", "-5,5");
    }

    SECTION("Integer addition") {
        run_jit_test(R"(let x = 5 let y = 10 printout x + y)", "15");
    }

    SECTION("Integer subtraction") {
        run_jit_test(R"(let x = 5 let y = 10 printout y - x)", "5");
    }

    SECTION("Integer add and subtract negatives") {
        run_jit_test(
            R"(printout -5 + 10, ",", 10 + -5, ",", -5 - 10, ",", 10 - -5)",
            "5,5,-15,15"
        );
    }

    SECTION("Integer multiplication") {
        run_jit_test(
            R"(printout 5 * 10, ",", 2 * -3, ",", 7 * 0, ",", -1 * 1)",
            "50,-6,0,-1"
        );
    }

    SECTION("Integer division") {
        run_jit_test(
            R"(printout 10 / 5, ",", 7 / 2, ",", -9 / 3, ",", 1 / -1)",
            "2,3,-3,-1"
        );
    }

    SECTION("Integer remainder") {
        run_jit_test(
            R"(printout 17 % 5, ",", 17 % -5, ",", -17 % 5, ",", -17 % -5)",
            "2,2,-2,-2"
        );
    }

    SECTION("Integer comparison LT") {
        run_jit_test(R"(printout 1 < 2, 2 < 1, 1 < 1)", "truefalsefalse");
    }

    SECTION("Integer comparison GT") {
        run_jit_test(R"(printout 2 > 1, 1 > 2, 1 > 1)", "truefalsefalse");
    }

    SECTION("Integer comparison LE") {
        run_jit_test(R"(printout 1 <= 2, 2 <= 1, 1 <= 1)", "truefalsetrue");
    }

    SECTION("Integer comparison GE") {
        run_jit_test(R"(printout 2 >= 1, 1 >= 2, 1 >= 1)", "truefalsetrue");
    }

    SECTION("Integer comparison EQ and NEQ") {
        run_jit_test(
            R"(printout 1 == 1, 1 != 1, 1 == 2, 1 != 2)",
            "truefalsefalsetrue"
        );
    }
}

TEST_CASE("JIT float operators", "[jit]") {
    SECTION("Unary minus") {
        run_jit_test(R"(let x = -5.5 printout x, ",", -x)", "-5.5,5.5");
    }

    SECTION("Float addition") {
        run_jit_test(R"(let x = 5.5 let y = 10.2 printout x + y)", "15.7");
    }

    SECTION("Float subtraction") {
        run_jit_test(R"(let x = 5.5 let y = 10.2 printout y - x)", "4.7");
    }

    SECTION("Float multiplication") {
        run_jit_test(
            R"(printout 2.0 * 4.0, ",", 0.5 * 0.25, ",", -8.0 * 0.125, ",", -1.5 * -2.0)",
            "8,0.125,-1,3"
        );
    }

    SECTION("Float division") {
        run_jit_test(
            R"(printout 8.0 / 4.0, ",", 0.5 / 0.25, ",", -8.0 / 0.125, ",", -1.5 / -2.0)",
            "2,2,-64,0.75"
        );
    }

    SECTION("Float comparison LT") {
        run_jit_test(
            R"(printout 1.0 < 2.0, 2.0 < 1.0, 1.0 < 1.0)",
            "truefalsefalse"
        );
    }

    SECTION("Float comparison GT") {
        run_jit_test(
            R"(printout 2.0 > 1.0, 1.0 > 2.0, 1.0 > 1.0)",
            "truefalsefalse"
        );
    }

    SECTION("Float comparison LE") {
        run_jit_test(
            R"(printout 1.0 <= 2.0, 2.0 <= 1.0, 1.0 <= 1.0)",
            "truefalsetrue"
        );
    }

    SECTION("Float comparison GE") {
        run_jit_test(
            R"(printout 2.0 >= 1.0, 1.0 >= 2.0, 1.0 >= 1.0)",
            "truefalsetrue"
        );
    }

    SECTION("Float comparison EQ and NEQ") {
        run_jit_test(
            R"(printout 1.0 == 1.0, 1.0 != 1.0, 1.0 == 2.0, 1.0 != 2.0)",
            "truefalsefalsetrue"
        );
    }
}

TEST_CASE("JIT grouped expressions", "[jit]") {
    SECTION("Order of operations 1") {
        run_jit_test(R"(printout (2 + 3) * (4 - 1))", "15");
    }

    SECTION("Order of operations 2") {
        run_jit_test(R"(printout 2 + 3 * 4)", "14");
    }

    SECTION("Order of operations 3") {
        run_jit_test(R"(printout 4 * (2 + 3))", "20");
    }
}

TEST_CASE("JIT assign expressions", "[jit]") {
    SECTION("Assignment 1") {
        run_jit_test(R"(let var x = 1 x = 2 printout x)", "2");
    }

    SECTION("Assignment 2") {
        run_jit_test(
            R"(let var x = 5 printout x, ",", (x = 10), ",", x)",
            "5,10,10"
        );
    }

    SECTION("Assignment chain") {
        run_jit_test(
            R"(let var x = 1 let var y = 2 let var z = 3 x = y = z printout x, ",", y, ",", z)",
            "3,3,3"
        );
    }

    SECTION("Compound assignment") {
        run_jit_test(
            R"(let var x = 5 
            x += 10 printout x 
            x -= 3 printout ",", x 
            x *= 2 printout ",", x 
            x /= 4 printout ",", x
            x %= 3 printout ",", x
            )",
            "15,12,24,6,0"
        );
    }
}

TEST_CASE("JIT sizeof expressions", "[jit]") {
    SECTION("Size of int") {
        run_jit_test(R"(printout sizeof i32)", "4");
    }

    SECTION("Size of float") {
        run_jit_test(R"(printout sizeof f64)", "8");
    }

    SECTION("Size of bool") {
        run_jit_test(R"(printout sizeof bool)", "1");
    }

    SECTION("Size of type of") {
        run_jit_test(
            R"(
        let var x = 42_i16
        printout sizeof typeof(x)
        )",
            "2"
        );
    }
}

TEST_CASE("JIT cast expressions", "[jit]") {
    SECTION("Cast NoOp") {
        run_jit_test("let a: i32 = 1 let b: i32 = a as i32 printout b", "1");
    }

    SECTION("Cast IntToBool 1") {
        run_jit_test(
            "let a: i32 = 1 let b: bool = a as bool printout b",
            "true"
        );
    }

    SECTION("Cast IntToBool 2") {
        run_jit_test(
            "let a: i32 = 0 let b: bool = a as bool printout b",
            "false"
        );
    }

    SECTION("Cast IntToBool 3") {
        run_jit_test(
            "let a: i32 = -42 let b: bool = a as bool printout b",
            "true"
        );
    }

    SECTION("Cast IntToBool 4") {
        run_jit_test(
            "let a: u32 = 1_u32 let b: bool = a as bool printout b",
            "true"
        );
    }

    SECTION("Cast FPToBool 1") {
        run_jit_test(
            "let a: f64 = 3.14 let b: bool = a as bool printout b",
            "true"
        );
    }

    SECTION("Cast FPToBool 2") {
        run_jit_test(
            "let a: f64 = 0.0 let b: bool = a as bool printout b",
            "false"
        );
    }

    SECTION("Cast FPToBool 3") {
        run_jit_test(
            "let a: f32 = -2.71_f32 let b: bool = a as bool printout b",
            "true"
        );
    }

    SECTION("Cast FPToBool 4") {
        run_jit_test(
            "let a: f64 = nan let b: bool = a as bool printout b",
            "true"
        );
    }

    SECTION("Cast SignExt 1") {
        run_jit_test(
            "let a: i8 = -1_i8 let b: i32 = a as i32 printout b",
            "-1"
        );
    }

    SECTION("Cast SignExt 2") {
        run_jit_test(
            "let a: i8 = 42_i8 let b: i32 = a as i32 printout b",
            "42"
        );
    }

    SECTION("Cast ZeroExt 1") {
        run_jit_test(
            "let a: u8 = 255_u8 let b: u32 = a as u32 printout b",
            "255"
        );
    }

    SECTION("Cast ZeroExt 2") {
        run_jit_test(
            "let a: u8 = 255_u8 let b: i32 = a as i32 printout b",
            "255"
        );
    }

    SECTION("Cast ZeroExt 3") {
        run_jit_test(
            "let a: i8 = -1_i8 let b: u32 = a as u32 printout b",
            "255"
        );
    }

    SECTION("Cast FPExt") {
        run_jit_test(
            "let a: f32 = 3.14_f32 let b: f64 = a as f64 printout b",
            "3.14"
        );
    }

    SECTION("Cast IntTrunc 1") {
        run_jit_test("let a: i32 = 300 let b: i8 = a as i8 printout b", "44");
    }

    SECTION("Cast IntTrunc 2") {
        run_jit_test(
            "let a: i32 = -2147483648 let b: i8 = a as i8 printout b",
            "0"
        );
    }

    SECTION("Cast FPTrunc") {
        run_jit_test(
            "let a: f64 = 3.1415926535 let b: f32 = a as f32 printout b",
            "3.14159"
        );
    }

    SECTION("Cast FPToSInt 1") {
        run_jit_test(
            "let a: f64 = 42.99 let b: i32 = a as i32 printout b",
            "42"
        );
    }

    SECTION("Cast FPToSInt 2") {
        run_jit_test(
            "let a: f64 = -42.99 let b: i32 = a as i32 printout b",
            "-42"
        );
    }

    SECTION("Cast FPToSInt 3") {
        run_jit_test(
            "let a: f64 = 1e20 let b: i32 = a as i32 printout b",
            "2147483647"
        );
    }

    SECTION("Cast FPToSInt 4") {
        run_jit_test(
            "let a: f64 = -1e20 let b: i32 = a as i32 printout b",
            "-2147483648"
        );
    }

    SECTION("Cast FPToUInt 1") {
        run_jit_test(
            "let a: f64 = 42.99 let b: u32 = a as u32 printout b",
            "42"
        );
    }

    SECTION("Cast FPToUInt 2") {
        run_jit_test(
            "let a: f64 = -42.99 let b: u32 = a as u32 printout b",
            "0"
        );
    }

    SECTION("Cast FPToUInt 3") {
        run_jit_test(
            "let a: f64 = 1e20 let b: u32 = a as u32 printout b",
            "4294967295"
        );
    }

    SECTION("Cast SIntToFP 1") {
        run_jit_test("let a: i32 = 42 let b: f64 = a as f64 printout b", "42");
    }

    SECTION("Cast SIntToFP 2") {
        run_jit_test(
            "let a: i32 = -42 let b: f64 = a as f64 printout b",
            "-42"
        );
    }

    SECTION("Cast UIntToFP 1") {
        run_jit_test(
            "let a: u32 = 42_u32 let b: f64 = a as f64 printout b",
            "42"
        );
    }

    SECTION("Cast UIntToFP 2") {
        run_jit_test(
            "let a: u32 = 4294967295_u32 let b: f64 = a as f64 printout b",
            "4.29497e+09"
        );
    }
}

TEST_CASE("JIT block expressions", "[jit]") {
    SECTION("Simple block expression") {
        run_jit_test(R"(block { yield 5 })");
    }

    SECTION("Block expression 1") {
        run_jit_test("let var x = 1 x = block { yield 2 } printout x", "2");
    }

    SECTION("Block expression 2") {
        run_jit_test(
            "let var x = 1 x = block { yield x * 2 + 1 } printout x",
            "3"
        );
    }

    SECTION("Block expression 3") {
        run_jit_test(
            "let var x = 1 let var y = 2 x = block { let var y = x + 3 "
            "yield y "
            "} printout x, \",\", y",
            "4,2"
        );
    }

    SECTION("Block expression 4") {
        run_jit_test(
            "let var x = 1 x = block { yield 2 * block { yield 3 } } "
            "printout "
            "x",
            "6"
        );
    }
}

TEST_CASE("JIT tuple expressions", "[jit]") {
    SECTION("Tuple expression 1") {
        run_jit_test(
            R"(let x = (1, 2, 3) printout x.0, ",", x.1, ",", x.2)",
            "1,2,3"
        );
    }

    SECTION("Tuple expression 2") {
        run_jit_test(
            R"(let x = (1, (2, 3), 4) printout x.0, ",", x.1.0, ",", x.1.1, ",", x.2)",
            "1,2,3,4"
        );
    }

    SECTION("Tuple assignment 1") {
        run_jit_test(
            R"(let var x = (1, 2) x.0 = 3 x.1 = 4 printout x.0, ",", x.1)",
            "3,4"
        );
    }

    SECTION("Tuple assignment 2") {
        run_jit_test(
            R"(let var x = (1, (2, 3)) x.1.0 = 4 x.1.1 = 5 printout x.0, ",", x.1.0, ",", x.1.1)",
            "1,4,5"
        );
    }

    SECTION("Tuple printing 1") {
        run_jit_test(R"(printout (1, 2, 3))", "(1, 2, 3)");
    }

    SECTION("Tuple printing 2") {
        run_jit_test(
            R"(printout (1, (2.0, true), "hello"))",
            "(1, (2, true), \"hello\")"
        );
    }

    SECTION("Tuple printing 3") {
        run_jit_test(R"(printout ())", "()");
    }

    SECTION("Tuple printing 4") {
        run_jit_test("let var x = (1, 2) x.0 = 3 printout x", "(3, 2)");
    }
}

TEST_CASE("JIT if expressions", "[jit]") {
    SECTION("If expression 1") {
        run_jit_test(
            R"(if true { printout "true" } else { printout "false" })",
            "true"
        );
    }

    SECTION("If expression 2") {
        run_jit_test(
            R"(if false { printout "true" } else { printout "false" })",
            "false"
        );
    }

    SECTION("If expression 3") {
        run_jit_test(
            R"(let var x = 1 if true { x = 2 } else { x = 3 } printout x)",
            "2"
        );
    }

    SECTION("If expression 4") {
        run_jit_test(
            R"(
            if true:
                printout "true"
            else:
                printout "false"
            )",
            "true"
        );
    }

    SECTION("If expression 5") {
        run_jit_test(
            R"(
            let x = if true then 1 else 2
            printout x
            )",
            "1"
        );
    }

    SECTION("If expression 6") {
        run_jit_test(
            R"(
            let x = if false { yield 2 + 3 } else { yield 2 * 3 }
            printout x
            )",
            "6"
        );
    }

    SECTION("If expression 7") {
        run_jit_test(
            R"(
            if true { printout "1" }
            if false { printout "2" }
            if true { printout "3" }
            )",
            "13"
        );
    }

    SECTION("If else if expression 1") {
        run_jit_test(
            R"(
            let var x = 1
            if false {
                x = 2
            } else if true {
                x = 3
            } else {
                x = 4
            }
            printout x
            )",
            "3"
        );
    }

    SECTION("If else if expression 2") {
        run_jit_test(
            R"(
            let x =
            if false {
                yield 2
            } else if false {
                yield 3
            } else {
                yield 4
            }
            printout x
            )",
            "4"
        );
    }
}

TEST_CASE("JIT logical expressions", "[jit]") {
    SECTION("Logical OR") {
        run_jit_test(R"(let x = false printout true or x)", "true");
    }

    SECTION("Multiple logical ORs") {
        run_jit_test(R"(printout false or false or false)", "false");
    }

    SECTION("Logical AND") {
        run_jit_test(R"(let x = true printout false and x)", "false");
    }

    SECTION("Multiple logical ANDs") {
        run_jit_test(R"(printout true and true and true)", "true");
    }

    SECTION("Combined logical expressions") {
        run_jit_test(R"(printout true and (false or true))", "true");
    }

    SECTION("Logical expression with blocks") {
        run_jit_test(
            R"(printout true and if true then true else false)",
            "true"
        );
    }

    SECTION("Unary NOT") {
        run_jit_test(R"(let x = false printout not x, !x)", "truetrue");
    }
}

TEST_CASE("JIT while loop expressions", "[jit]") {
    SECTION("Simple while loop") {
        run_jit_test(
            R"(
            let var x = 0
            while false:
                x = x + 1
            printout x
            )",
            "0"
        );
    }

    SECTION("While loop 1") {
        run_jit_test(
            R"(
            let var x = 0
            while x < 5:
                x = x + 1
            printout x
            )",
            "5"
        );
    }

    SECTION("While loop 2") {
        run_jit_test(
            R"(
            let var x = 10
            while x > 0:
                x = x - 2
            printout x
            )",
            "0"
        );
    }

    SECTION("While loop 3") {
        run_jit_test(
            R"(
            let var x = 1
            while x < 100:
                x = x * 2
            printout x
            )",
            "128"
        );
    }

    SECTION("While loop 4") {
        run_jit_test(
            R"(
            let var x = 5
            while x >= 0:
                x = x - 1
            printout x
            )",
            "-1"
        );
    }

    SECTION("While loop 5") {
        run_jit_test(
            R"(
            let var x = 0
            while x < 5:
                printout x
                x = x + 1
            )",
            "01234"
        );
    }

    SECTION("While loop with inner conditional expr") {
        run_jit_test(
            R"(
            let var x = 0
            while true:
                if true:
                    break void
            printout x
            )",
            "0"
        );
    }

    SECTION("While loop with break") {
        run_jit_test(
            R"(
            let var x = 0
            while x < 5:
                if x == 3:
                    break void
                x = x + 1
            printout x
            )",
            "3"
        );
    }

    SECTION("While loop short form") {
        run_jit_test(
            R"(
            let var x = 0
            while x < 5 do x = x + 1
            printout x
            )",
            "5"
        );
    }

    SECTION("While loop with continue") {
        run_jit_test(
            R"(
            let var x = 0
            while x < 10:
                x = x + 1
                if x % 2 == 0:
                    continue
                printout x
            )",
            "13579"
        );
    }

    SECTION("FizzBuzz") {
        run_jit_test(
            R"(
            let var i = 1
            while i <= 15:
                if i % 3 == 0 and i % 5 == 0:
                    printout "FizzBuzz\n"
                else if i % 3 == 0:
                    printout "Fizz\n"
                else if i % 5 == 0:
                    printout "Buzz\n"
                else:
                    printout i, "\n"
                i += 1
            )",
            "1\n2\nFizz\n4\nBuzz\nFizz\n7\n8\nFizz\nBuzz\n11\nFizz\n13\n14"
            "\n"
            "FizzBuzz\n"
        );
    }
}

TEST_CASE("JIT do-while loop expressions", "[jit]") {
    SECTION("Simple do-while loop") {
        run_jit_test(
            R"(
            let var x = 0
            do:
                x = x + 1
            while false
            printout x
            )",
            "1"
        );
    }

    SECTION("Do-while loop 1") {
        run_jit_test(
            R"(
            let var x = 0
            do:
                x = x + 2
            while x < 10
            printout x
            )",
            "10"
        );
    }

    SECTION("Do-while loop 2") {
        run_jit_test(
            R"(
            let var x = 0
            do:
                x = x + 1
                printout x
            while x < 3
            )",
            "123"
        );
    }

    SECTION("Do-while loop 3") {
        run_jit_test(
            R"(
            let var x = 0
            do:
                x = x - 1
                printout x
            while x > 0
            )",
            "-1"
        );
    }

    SECTION("Do-while short form") {
        run_jit_test(
            R"(
            let var x = 0
            do x = x + 1 while false
            printout x
            )",
            "1"
        );
    }

    SECTION("Do-while loop with continue") {
        run_jit_test(
            R"(
            let var x = 0
            do:
                x = x + 1
                if x % 2 == 0:
                    continue
                printout x
            while x < 10
            )",
            "13579"
        );
    }
}

TEST_CASE("JIT non-conditional loop expressions", "[jit]") {
    SECTION("Non-conditional loop 1") {
        run_jit_test(
            R"(
            let x = loop:
                break 1
            printout x
            )",
            "1"
        );
    }

    SECTION("Non-conditional loop 2") {
        run_jit_test(
            R"(
            let var x = 1
            let var i = 0
            let y =
            loop:
                if i > 3:
                    break x
                x = x * 2
                i = i + 1
            printout x, ",", y
            )",
            "16,16"
        );
    }

    SECTION("Nested loops") {
        run_jit_test(
            R"(
            loop:
                printout 1
                loop:
                    printout 2
                    break void
                    printout 3
                printout 4
                break void
                printout 5
            printout 6
            )",
            "1246"
        );
    }

    SECTION("Non-conditional loop break propagation") {
        run_jit_test(
            R"(
            let x = loop:
                let var i = 0
                break loop:
                    if i > 3:
                        break i
                    i = i + 1
            printout x
            )",
            "4"
        );
    }

    SECTION("Non-conditional loop with continue") {
        run_jit_test(
            R"(
            let var i = 0
            loop:
                i = i + 1
                if i % 2 == 0:
                    continue
                printout i
                if i > 5:
                    break i
            )",
            "1357"
        );
    }
}

TEST_CASE("JIT pointers", "[jit]") {
    SECTION("Pointer read") {
        run_jit_test(
            R"(
            let x = 10
            let p = @x
            printout unsafe { yield ^p }
            )",
            "10"
        );
    }

    SECTION("Pointer write") {
        run_jit_test(
            R"(
            let var x = 10
            let p = var@x
            unsafe { ^p = 20 }
            printout x
            )",
            "20"
        );
    }

    SECTION("Pointer reassignment") {
        run_jit_test(
            R"(
            let var x = 10
            let var y = 20
            let var p = var@x
            unsafe { ^p = 30 }
            printout x, ",", y, ","
            p = var@y
            unsafe { ^p = 40 }
            printout x, ",", y
            )",
            "30,20,30,40"
        );
    }

    SECTION("Pointer to pointer") {
        run_jit_test(
            R"(
            let var x = 10
            let p1 = var@x
            let p2 = @p1
            unsafe { ^^p2 = 20 }
            printout x
            )",
            "20"
        );
    }

    SECTION("Pointer comparison") {
        run_jit_test(
            R"(
            let var x = 10
            let var y = 20
            let p1 = var@x
            let p2 = var@y
            printout p1 == p2, ",", p1 != p2, ",", p1 == @x, ",", p2 == @y
            )",
            "false,true,true,true"
        );
    }

    SECTION("Pointer comparison different types") {
        run_jit_test(
            R"(
            let var x: i32 = 10
            let var y: f64 = 20.0
            let p1 = var@x
            let p2 = var@y
            printout p1 == p2, ",", p1 != p2
            )",
            "false,true"
        );
    }
}

TEST_CASE("JIT static vars", "[jit]") {
    SECTION("Static variable assigned after declaration") {
        run_jit_test(
            R"(
            static var counter: i32
            counter = 42
            printout counter
            )",
            "42"
        );
    }

    SECTION("Static variable assigned before declaration") {
        run_jit_test(
            R"(
            counter = 37
            static var counter: i32
            printout counter
            )",
            "37"
        );
    }

    SECTION("Static variable with initializer 1") {
        run_jit_test(
            R"(
            static var counter: i32 = 100
            printout counter
            )",
            "100"
        );
    }

    SECTION("Static variable with initializer 2") {
        run_jit_test(
            R"(
            static var counter: i32 = 100
            counter = 200
            printout counter
            )",
            "200"
        );
    }

    SECTION("Static variable with array initializer") {
        run_jit_test(
            R"(
            static var arr: [i32; 3] = [1, 2, 3]
            printout arr
            )",
            "[1, 2, 3]"
        );
    }

    SECTION("Static variable printed before declaration") {
        run_jit_test(
            R"(
            printout counter
            static var counter: i32 = 50
            )",
            "50"
        );
    }
}

TEST_CASE("JIT functions", "[jit]") {
    SECTION("Simple function") {
        run_jit_test(
            R"(
            func answer() -> i32 => 42
            )"
        );
    }

    SECTION("Function call") {
        run_jit_test(
            R"(
            func answer() -> i32 => 42
            printout answer()
            )",
            "42"
        );
    }

    SECTION("Function braced form") {
        run_jit_test(
            R"(
            func answer() -> i32 {
                return 42
            }
            printout answer()
            )",
            "42"
        );
    }

    SECTION("Function braced form with yield") {
        run_jit_test(
            R"(
            func answer() -> i32 {
                yield 42
            }
            printout answer()
            )",
            "42"
        );
    }

    SECTION("Function indented form") {
        run_jit_test(
            R"(
            func answer() -> i32:
                return 42
            printout answer()
            )",
            "42"
        );
    }

    SECTION("Function with multiple yields") {
        run_jit_test(
            R"(
            func answer() -> i32 {
                yield 17
                yield 42
                yield 37
            }
            printout answer()
            )",
            "37"
        );
    }

    SECTION("Function with no return value") {
        run_jit_test(
            R"(
            func greet() {
                printout "Hello!"
            }
            greet()
            )",
            "Hello!"
        );
    }

    SECTION("Function with parameters 1") {
        run_jit_test(
            R"(
            func increment(x: i32) -> i32 {
                return x + 1
            }
            printout increment(5)
            )",
            "6"
        );
    }

    SECTION("Function with parameters 2") {
        run_jit_test(
            R"(
            func add(x: i32, y: i32) -> i32 {
                return x + y
            }
            printout add(5, 10)
            )",
            "15"
        );
    }

    SECTION("Function overloading 1") {
        run_jit_test(
            R"(
            func greet() {
                printout "Hello, World!"
            }
            func greet(name: str) {
                printout "Hello, ", name, "!"
            }
            greet()
            printout "\n"
            greet("Alice")
            )",
            "Hello, World!\nHello, Alice!"
        );
    }

    SECTION("Function overloading 2") {
        run_jit_test(
            R"(
            func increment(x: i32) -> i32 {
                return x + 1
            }
            func increment(x: f64) -> f64 {
                return x + 1.0
            }
            printout increment(5), ",", increment(5.5)
            )",
            "6,6.5"
        );
    }

    SECTION("Function with pointer parameter") {
        run_jit_test(
            R"(
            func set_to_ten(x: var@i32) {
                unsafe { ^x = 10 }
            }
            let var y = 0
            set_to_ten(var@y)
            printout y
            )",
            "10"
        );
    }

    SECTION("Function pointer call") {
        run_jit_test(
            R"(
        func add(a: i32, b: i32) -> i32 => a + b
        let func_ptr = add
        let result: i32 = func_ptr(1, 2)
        printout result
        )",
            "3"
        );
    }

    SECTION("Overloaded function pointer call") {
        run_jit_test(
            R"(
        func add(a: i32, b: i32) -> i32 => a + b
        func add(a: f64, b: f64) -> f64 => a + b
        let func_ptr = add
        printout func_ptr(1, 3), ", ", func_ptr(2.5, 2.5)
        )",
            "4, 5"
        );
    }

    SECTION("Void function") {
        run_jit_test(
            R"(
        func say_hello() -> void {
            printout "Hello!"
        }
        let x = say_hello()
        printout x
        )",
            "Hello!void"
        );
    }
}

TEST_CASE("JIT arrays", "[jit]") {
    SECTION("Array creation and access") {
        run_jit_test(
            R"(
            let arr = [1, 2, 3, 4, 5]
            printout arr[0], ",", arr[2], ",", arr[4]
            )",
            "1,3,5"
        );
    }

    SECTION("Array non constant expression") {
        run_jit_test(
            R"(
            let elem1 = 1
            let elem2 = 2
            let elem3 = 3
            let arr = [elem1, elem2, elem3]
            printout arr[0], ",", arr[1], ",", arr[2]
            )",
            "1,2,3"
        );
    }

    SECTION("Array assignment") {
        run_jit_test(
            R"(
            let var arr = [10, 20, 30]
            arr[1] = 99
            printout arr[0], ",", arr[1], ",", arr[2]
            )",
            "10,99,30"
        );
    }

    SECTION("Array size") {
        run_jit_test(
            R"(
            let arr = [1, 2, 3, 4, 5, 6]
            printout "sizeof arr: ", sizeof typeof(arr)
            printout "\nsizeof arr[0]: ", sizeof typeof(arr[0])
            printout "\nlength arr: ", sizeof typeof(arr) / sizeof typeof(arr[0])
            )",
            "sizeof arr: 24\nsizeof arr[0]: 4\nlength arr: 6"
        );
    }

    SECTION("Multi-dimensional arrays") {
        run_jit_test(
            R"(
            let matrix = [[1, 2, 3], [4, 5, 6], [7, 8, 9]]
            printout matrix[0][0], ",", matrix[1][1], ",", matrix[2][2]
            )",
            "1,5,9"
        );
    }

    SECTION("Array runtime bounds check (>= length)") {
        run_jit_test(
            R"(
            let arr = [1, 2, 3]
            printout arr[3]
            )",
            JITTestOptions{.expect_panic = true}
        );
    }

    SECTION("Array runtime bounds check (< 0)") {
        run_jit_test(
            R"(
            let arr = [1, 2, 3]
            printout arr[-1]
            )",
            JITTestOptions{.expect_panic = true}
        );
    }

    SECTION("Array shallow copy") {
        run_jit_test(
            R"(
            let var a = [1, 1]
            let var b = a
            a[0] = 2
            b[1] = 3
            printout a[0], a[1], b[0], b[1]
            )",
            "2113"
        );
    }

    SECTION("Print array") {
        run_jit_test(
            R"(
            let arr = [8, 16, 32, 64]
            printout arr
            )",
            "[8, 16, 32, 64]"
        );
    }

    SECTION("Print empty array") {
        run_jit_test(
            R"(
            let arr = []
            printout arr
            )",
            "[]"
        );
    }

    SECTION("Print nested arrays") {
        run_jit_test(
            R"(
            let arr = [[1, 2], [3, 4], [5, 6]]
            printout arr
            )",
            "[[1, 2], [3, 4], [5, 6]]"
        );
    }
}

TEST_CASE("JIT objects", "[jit]") {
    SECTION("Object creation and field access") {
        run_jit_test(
            R"(
            let obj = { name: "Alice", age: 30 }
            printout obj.name, ",", obj.age
            )",
            "Alice,30"
        );
    }

    SECTION("Object field assignment") {
        run_jit_test(
            R"(
            let var obj = { var name: "Bob", var age: 25 }
            obj.name = "Charlie"
            obj.age = 35
            printout obj.name, ",", obj.age
            )",
            "Charlie,35"
        );
    }

    SECTION("Nested objects") {
        run_jit_test(
            R"(
            let obj = { person: { name: "Dave", age: 40 }, city: "New York" }
            printout obj.person.name, ",", obj.person.age, ",", obj.city
            )",
            "Dave,40,New York"
        );
    }

    SECTION("Object with array field") {
        run_jit_test(
            R"(
            let obj = { name: "Eve", scores: [90, 85, 92] }
            printout obj.name, ",", obj.scores[0], ",", obj.scores[1], ",",
            obj.scores[2]
            )",
            "Eve,90,85,92"
        );
    }

    SECTION("Object printing") {
        run_jit_test(
            R"(
            let obj = { name: "Frank", age: 28 }
            printout obj
            )",
            "{name: \"Frank\", age: 28}"
        );
    }
}

TEST_CASE("JIT alloc and dealloc", "[jit]") {
    SECTION("Alloc and dealloc integer") {
        run_jit_test(
            R"(
            let p = alloc i32
            printout unsafe { 
                ^p = 123
                yield ^p 
                dealloc p
            }
            )",
            "123"
        );
    }

    SECTION("Alloc and dealloc float") {
        run_jit_test(
            R"(
            let p = alloc f64 with 3.14
            printout unsafe { yield ^p }
            unsafe { dealloc p }
            )",
            "3.14"
        );
    }

    SECTION("Alloc and dealloc array") {
        run_jit_test(
            R"(
            let p = alloc with [1, 2, 3, 4, 5]
            let arr = unsafe { yield ^p }
            printout arr[0], ",", arr[4]
            unsafe { dealloc p }
            )",
            "1,5"
        );
    }

    SECTION("Alloc dynamic array") {
        run_jit_test(
            R"(
            let size = 4
            let p = alloc for size of i32
            unsafe {
                ^p = [10, 20, 30, 40]
                printout p[0], ",", p[3]
                dealloc p
            }
            )",
            "10,40"
        );
    }

    SECTION("Alloc negative size") {
        run_jit_test(
            R"(
            let size = -5
            let p = alloc for size of i32
            )",
            JITTestOptions{.expect_panic = true}
        );
    }

    SECTION("Alloc in block") {
        run_jit_test(
            R"(
            block {
                let p = alloc i32 with 42
                printout unsafe { yield ^p }
                unsafe { dealloc p }
            }
            printout " done"
            )",
            "42 done"
        );
    }
}

TEST_CASE("JIT namespaces", "[jit]") {
    SECTION("Namespace declaration and access") {
        run_jit_test(
            R"(
            namespace math {
                func add(a: i32, b: i32) -> i32 => a + b
            }
            printout math::add(3, 4)
            )",
            "7"
        );
    }

    SECTION("Nested namespaces") {
        run_jit_test(
            R"(
            namespace outer {
                namespace inner {
                    func greet() -> str => "Hello from inner!"
                }
            }
            printout outer::inner::greet()
            )",
            "Hello from inner!"
        );
    }

    SECTION("Namespace with variables") {
        run_jit_test(
            R"(
            namespace config {
                static var version: str
            }
            config::version = "1.0.0"
            printout config::version
            )",
            "1.0.0"
        );
    }

    SECTION("Namespace with functions and variables") {
        run_jit_test(
            R"(
            namespace utils {
                static var count: i32
                func increment() {
                    count += 1
                }
                func get_count() -> i32 => count
            }
            utils::count = 0
            utils::increment()
            utils::increment()
            printout utils::get_count()
            )",
            "2"
        );
    }

    SECTION("Namespace access before declaration") {
        run_jit_test(
            R"(
            printout math::add(1, 2)
            namespace math {
                func add(a: i32, b: i32) -> i32 => a + b
            }
            )",
            "3"
        );
    }

    SECTION("Namespace with overloaded functions") {
        run_jit_test(
            R"(
            namespace math {
                func add(a: i32, b: i32) -> i32 => a + b
                func add(a: f64, b: f64) -> f64 => a + b
            }
            printout math::add(1, 2), ", ", math::add(1.5, 2.5)
            )",
            "3, 4"
        );
    }
}

TEST_CASE("JIT extern block", "[jit]") {
    SECTION("Extern block with nonexistent function") {
        run_jit_test(
            R"(
            extern "C" math {
                func nonexistent_function(x: i32) -> i32
            }
            )",
            JITTestOptions{.expected_error_code = Err::JITSessionError}
        );
    }

    SECTION("Extern block with real function") {
        run_jit_test(
            R"(
            extern "C" math {
                func sqrt(x: f64) -> f64
            }
            printout math::sqrt(16.0)
            )",
            JITTestOptions{
                .expected_output = "4",
                .static_library_paths = {
                    nico::test_config::nico_testlib_example_lib_path
                }
            }
        );
    }

    SECTION("Extern block with custom example function") {
        run_jit_test(
            R"(
            extern "C" example {
                func examplelib_get_constant() -> i32
            }
            printout example::examplelib_get_constant()
            )",
            JITTestOptions{
                .expected_output = "42",
                .static_library_paths = {
                    nico::test_config::nico_testlib_example_lib_path
                }
            }
        );
    }

    SECTION("Extern block with void function") {
        run_jit_test(
            R"(
            extern "C" example {
                func examplelib_print_greeting() -> void
            }
            example::examplelib_print_greeting()
            )",
            JITTestOptions{
                .expected_output = "Hello from the example library!\n",
                .static_library_paths = {
                    nico::test_config::nico_testlib_example_lib_path
                }
            }
        );
    }

    SECTION("Extern block with example variable") {
        run_jit_test(
            R"(
            extern "C" example {
                static var examplelib_number: i32
            }
            printout example::examplelib_number
            )",
            JITTestOptions{
                .expected_output = "37",
                .static_library_paths = {
                    nico::test_config::nico_testlib_example_lib_path
                }
            }
        );
    }

    SECTION("Extern variadic function 1") {
        run_jit_test(
            R"(
            extern "C" example {
                func examplelib_sum(count: i32, ...) -> i32
            }
            printout example::examplelib_sum(4, 1, 2, 3, 4)
            )",
            JITTestOptions{
                .expected_output = "10",
                .static_library_paths = {
                    nico::test_config::nico_testlib_example_lib_path
                }
            }
        );
    }

    SECTION("Extern variadic function 2") {
        run_jit_test(
            R"(
            extern "C" example {
                func examplelib_sum(count: i32, ...) -> i32
            }
            printout example::examplelib_sum(3, 10, 20, 30), " "
            printout example::examplelib_sum(5, 1, 2, 3, 4, 5), " "
            printout example::examplelib_sum(0)
            )",
            JITTestOptions{
                .expected_output = "60 15 0",
                .static_library_paths = {
                    nico::test_config::nico_testlib_example_lib_path
                }
            }
        );
    }
}

TEST_CASE("JIT external linkage declarations", "[jit]") {
    SECTION("External function declaration 1") {
        run_jit_test(
            R"(
            extern "C" libinterop {
                func c_operate_two_numbers(a: i32, b: i32) -> i32
            }

            #[linkage("external")]
            func operate_two_numbers(a: i32, b: i32) -> i32 => a + b

            printout libinterop::c_operate_two_numbers(42, 10)
            )",
            JITTestOptions{
                .expected_output = "52",
                .static_library_paths = {
                    nico::test_config::nico_testlib_interop_lib_path
                }
            }
        );
    }

    SECTION("External function declaration 2") {
        run_jit_test(
            R"(
            extern "C" libinterop {
                func c_operate_two_numbers(a: i32, b: i32) -> i32
            }

            #[linkage("external")]
            func operate_two_numbers(a: i32, b: i32) -> i32 => a * b

            printout libinterop::c_operate_two_numbers(42, 10)
            )",
            JITTestOptions{
                .expected_output = "420",
                .static_library_paths = {
                    nico::test_config::nico_testlib_interop_lib_path
                }
            }
        );
    }

    SECTION("External function declaration with symbol change") {
        run_jit_test(
            R"(
            extern "C" libinterop {
                func c_operate_two_numbers(a: i32, b: i32) -> i32
            }

            #[linkage("external"), symbol("operate_two_numbers")]
            func operate(a: i32, b: i32) -> i32 => a - b

            printout libinterop::c_operate_two_numbers(42, 10)
            )",
            JITTestOptions{
                .expected_output = "32",
                .static_library_paths = {
                    nico::test_config::nico_testlib_interop_lib_path
                }
            }
        );
    }
}

TEST_CASE("JIT typedef declarations", "[jit]") {
    SECTION("Simple typedef") {
        run_jit_test(
            R"(
            typedef MyInt = i32
            let x: MyInt = 42
            printout x
            )",
            "42"
        );
    }

    SECTION("Typedef with struct") {
        run_jit_test(
            R"(
            typedef Point = { x: f64, y: f64 }
            let p: Point = { x: 1.5, y: 2.5 }
            printout p.x, ",", p.y
            )",
            "1.5,2.5"
        );
    }

    SECTION("Self referencial typedef") {
        run_jit_test(
            R"(
            typedef Node = { value: i32, next: @Node }
            let node1: Node = { value: 1, next: nullptr }
            let node2: Node = { value: 2, next: @node1 }
            unsafe:
                printout node2.value, ",", node2.next.value
            )",
            "2,1"
        );
    }
}

TEST_CASE("JIT struct declarations", "[jit]") {
    SECTION("Simple struct") {
        run_jit_test(
            R"(
            struct Point {
                field x: f64
                field y: f64
            }
            let p = new Point { x: 3.0, y: 4.0 }
            printout p.x, ",", p.y
            )",
            "3,4"
        );
    }

    SECTION("Struct printout") {
        run_jit_test(
            R"(
            struct Point {
                field x: f64
                field y: f64
            }
            let p = new Point { x: 3.0, y: 4.0 }
            printout p
            )",
            "::test:::Point{x: 3, y: 4}"
        );
    }

    SECTION("Struct update fields") {
        run_jit_test(
            R"(
            struct Point {
                field var x: f64
                field var y: f64
            }
            let var p = new Point { x: 3.0, y: 4.0 }
            printout p, "\n"
            p.x = 5.0
            p.y = 6.0
            printout p
            )",
            "::test:::Point{x: 3, y: 4}\n::test:::Point{x: 5, y: 6}"
        );
    }

    SECTION("Struct use before declare") {
        run_jit_test(
            R"(
            let p = new Point { x: 1.0, y: 2.0 }
            printout p

            struct Point {
                field x: f64
                field y: f64
            }
            )",
            "::test:::Point{x: 1, y: 2}"
        );
    }

    SECTION("Struct self referencing") {
        run_jit_test(
            R"(
            struct Node {
                field value: i32
                field next: @Node
            }
            let node1 = new Node { value: 1, next: nullptr }
            let node2 = new Node { value: 2, next: @node1 }
            unsafe:
                printout node2.value, ",", node2.next.value
            )",
            "2,1"
        );
    }
}
