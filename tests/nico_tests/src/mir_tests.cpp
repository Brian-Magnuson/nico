#include <catch2/catch_test_macros.hpp>

#include "nico_core/frontend/components/global_checker.h"
#include "nico_core/frontend/components/lexer.h"
#include "nico_core/frontend/components/local_checker.h"
#include "nico_core/frontend/components/mir_builder.h"
#include "nico_core/frontend/components/parser.h"
#include "nico_core/shared/diagnostics.h"

#include "nico_core/shared/utils.h"
#include "nico_tests/utils/test_utils.h"

/**
 * @brief An options struct for configuring MIR tests. This allows for more
 * flexible and comprehensive testing of various MIR behaviors, including
 * expected outputs, error codes, panics, and more.
 */
struct MIRTestOptions {
    // The expected output of the JIT, if any. If not provided, the output will
    // not be checked.
    std::string_view expected_output;
    // Whether to print the symbol tree before building MIR. Defaults to false.
    bool print_symbol_tree = false;
    // Whether to print the MIR after building it. Defaults to false.
    bool print_mir = false;
};

/**
 * @brief Runs a MIR test with the given source code and options.
 *
 * @param source The source code to scan, parse, analyze, and run in the MIR
 * builder.
 * @param options The options for the test, including expected output and
 * printing flags. See the MIRTestOptions struct for more details on the
 * available options and their effects.
 */
void run_mir_test(
    std::string_view source, MIRTestOptions options = MIRTestOptions()
) {
    nico::MIRValue::reset_counters();
    nico::BasicBlock::reset_counters();
    auto file = nico::make_test_code_file(source);
    auto context = nico::FrontendContext::create(file);

    nico::Lexer::scan(context);
    nico::Parser::parse(context);
    nico::GlobalChecker::check(context);
    nico::LocalChecker::check(context);

    if (options.print_symbol_tree) {
        std::cout << context->symbol_tree->to_tree_string() << "\n";
    }

    nico::MIRBuilder::build_mir(context);
    if (options.print_mir) {
        std::cout << context->mir_module->to_string() << "\n";
    }

    CHECK(
        nico::remove_empty_lines(context->mir_module->to_string()) ==
        nico::remove_empty_lines(options.expected_output)
    );

    nico::Diagnostics::inst().reset();
}

/**
 * @brief Runs a simple MIR test with the given source code and expected output.
 *
 * This function is only for checking the expected output of the MIR. For all
 * other checks, use the overload that accepts MIRTestOptions.
 *
 * @param source The source code to scan, parse, analyze, and run in the MIR
 * builder.
 * @param expected_output The expected output of the MIR. If the output does not
 * match, the test will fail.
 */
void run_mir_test(std::string_view source, std::string_view expected_output) {
    run_mir_test(source, MIRTestOptions{expected_output});
}

TEST_CASE("MIR basic generation", "[mir]") {
    SECTION("Basic let statement") {
        run_mir_test(R"(let x = 5)", MIRTestOptions{.expected_output = R"(module
global ::test:::x (var@i32 ::test:::x)

func $script( ) -> void {
  entry#0 <-- [ ]
    store (i32 5) -> (var@i32 ::test:::x)
    jump exit#0
  exit#0 <-- [ entry#0 ]
    return
}
)"});
    }

    SECTION("Global let variable read and write") {
        run_mir_test(
            R"(
            let x = 5
            let y = x
            )",
            MIRTestOptions{.expected_output = R"(module
global ::test:::x (var@i32 ::test:::x)
global ::test:::y (var@i32 ::test:::y)

func $script( ) -> void {
  entry#0 <-- [ ]
    store (i32 5) -> (var@i32 ::test:::x)
    load (var@i32 ::test:::x) -> (i32 #0)
    store (i32 #0) -> (var@i32 ::test:::y)
    jump exit#0
  exit#0 <-- [ entry#0 ]
    return
}
)"}
        );
    }

    SECTION("Static variable zero initialization") {
        run_mir_test(
            R"(
            static var x: i32
            )",
            MIRTestOptions{.expected_output = R"(module
global ::test:::x (var@i32 ::test:::x) = (i32 zerovalue)

func $script( ) -> void {
  entry#0 <-- [ ]
    jump exit#0
  exit#0 <-- [ entry#0 ]
    return
})"}
        );
    }

    SECTION("Static variable read and write") {
        run_mir_test(
            R"(
            static var x: i32 = 5
            x = 10
            )",
            MIRTestOptions{.expected_output = R"(module
global ::test:::x (var@i32 ::test:::x) = (i32 5)

func $script( ) -> void {
  entry#0 <-- [ ]
    store (i32 10) -> (var@i32 ::test:::x)
    jump exit#0
  exit#0 <-- [ entry#0 ]
    return
}
)"}
        );
    }

    SECTION("Print statement") {
        run_mir_test(
            R"(
            let x = 5
            printout x
            )",
            MIRTestOptions{.expected_output = R"(module
global ::test:::x (var@i32 ::test:::x)

func $script( ) -> void {
  entry#0 <-- [ ]
    store (i32 5) -> (var@i32 ::test:::x)
    load (var@i32 ::test:::x) -> (i32 #0)
    printout (i32 #0)
    jump exit#0
  exit#0 <-- [ entry#0 ]
    return
}
)"}

        );
    }

    SECTION("Hello world") {
        run_mir_test(
            R"(
            printout "Hello, world!"
            )",
            MIRTestOptions{.expected_output = R"(module
func $script( ) -> void {
  entry#0 <-- [ ]
    printout (str "Hello, world!")
    jump exit#0
  exit#0 <-- [ entry#0 ]
    return
}
)"}
        );
    }

    SECTION("Addition") {
        run_mir_test(
            R"(
            let x = 5
            let y = 10
            let z = x + y
            )",
            MIRTestOptions{.expected_output = R"(module
global ::test:::x (var@i32 ::test:::x)
global ::test:::y (var@i32 ::test:::y)
global ::test:::z (var@i32 ::test:::z)

func $script( ) -> void {
  entry#0 <-- [ ]
    store (i32 5) -> (var@i32 ::test:::x)
    store (i32 10) -> (var@i32 ::test:::y)
    load (var@i32 ::test:::x) -> (i32 #0)
    load (var@i32 ::test:::y) -> (i32 #1)
    binary intadd (i32 #0) (i32 #1) -> (i32 #2)
    store (i32 #2) -> (var@i32 ::test:::z)
    jump exit#0
  exit#0 <-- [ entry#0 ]
    return
}
)"}
        );
    }
}

TEST_CASE("MIR panic", "[mir]") {
    SECTION("Panic without message") {
        run_mir_test(
            R"(
            panic
            )",
            MIRTestOptions{.expected_output = R"(module
func $script( ) -> void {
  entry#0 <-- [ ]
    panic
    jump exit#0
  exit#0 <-- [ entry#0 ]
    return
})"}
        );
    }

    SECTION("Panic with message") {
        run_mir_test(
            R"(
            panic with "This is a panic message."
            )",
            MIRTestOptions{.expected_output = R"(module
func $script( ) -> void {
  entry#0 <-- [ ]
    panic (str "This is a panic message.")
    jump exit#0
  exit#0 <-- [ entry#0 ]
    return
})"}
        );
    }

    SECTION("Panic with multiple messages") {
        run_mir_test(
            R"(
            panic with "This is the first message.", "This is the second message."
            )",
            MIRTestOptions{.expected_output = R"(module
func $script( ) -> void {
  entry#0 <-- [ ]
    panic (str "This is the first message.") (str "This is the second message.")
    jump exit#0
  exit#0 <-- [ entry#0 ]
    return
})"}
        );
    }
}

TEST_CASE("MIR arrays", "[mir]") {
    SECTION("Array creation") {
        run_mir_test(
            R"(
            let arr = [1, 2, 3, 4, 5]
            )",
            MIRTestOptions{.expected_output = R"(module
global ::test:::arr (var@[i32; 5] ::test:::arr)

func $script( ) -> void {
  entry#0 <-- [ ]
    store ([i32; 5] [ (i32 1) (i32 2) (i32 3) (i32 4) (i32 5) ]) -> (var@[i32; 5] ::test:::arr)
    jump exit#0
  exit#0 <-- [ entry#0 ]
    return
})"}
        );
    }

    SECTION("Array creation with variable elements") {
        run_mir_test(
            R"(
            let a = 1
            let b = 2
            let arr = [a, b, 3]
            )",
            MIRTestOptions{.expected_output = R"(module
global ::test:::a (var@i32 ::test:::a)
global ::test:::b (var@i32 ::test:::b)
global ::test:::arr (var@[i32; 3] ::test:::arr)

func $script( ) -> void {
  entry#0 <-- [ ]
    store (i32 1) -> (var@i32 ::test:::a)
    store (i32 2) -> (var@i32 ::test:::b)
    load (var@i32 ::test:::a) -> (i32 #0)
    load (var@i32 ::test:::b) -> (i32 #1)
    array [ (i32 #0) (i32 #1) (i32 3) ] -> ([i32; 3] #2)
    store ([i32; 3] #2) -> (var@[i32; 3] ::test:::arr)
    jump exit#0
  exit#0 <-- [ entry#0 ]
    return
})"}
        );
    }

    SECTION("Array access") {
        run_mir_test(
            R"(
                let arr = [1, 2, 3]
                let x = arr[0]
                )",
            MIRTestOptions{.expected_output = R"(module
global ::test:::arr (var@[i32; 3] ::test:::arr)
global ::test:::x (var@i32 ::test:::x)
func $script( ) -> void {
  entry#0 <-- [ ]
    store ([i32; 3] [ (i32 1) (i32 2) (i32 3) ]) -> (var@[i32; 3] ::test:::arr)
    binary uintge (i32 0) (u64 3) -> (bool #0)
    branch (bool #0) ? check_index_out_of_bounds#0 : check_ok#0
  exit#0 <-- [ check_index_out_of_bounds#0 check_ok#0 ]
    return
  check_index_out_of_bounds#0 <-- [ entry#0 ]
    panic (str "Array index out of bounds.")
    jump exit#0
  check_ok#0 <-- [ entry#0 ]
    array_gep (var@[i32; 3] ::test:::arr) (i32 0) -> (anyptr #1)
    load (anyptr #1) -> (i32 #2)
    store (i32 #2) -> (var@i32 ::test:::x)
    jump exit#0
})"}
        );
    }
}

TEST_CASE("MIR tuples", "[mir]") {
    SECTION("Tuple creation and access") {
        run_mir_test(
            R"(
            let tup = (1, 2, 3)
            )",
            MIRTestOptions{.expected_output = R"(module
global ::test:::tup (var@(i32, i32, i32) ::test:::tup)

func $script( ) -> void {
  entry#0 <-- [ ]
    store ((i32, i32, i32) { (i32 1) (i32 2) (i32 3) }) -> (var@(i32, i32, i32) ::test:::tup)
    jump exit#0
  exit#0 <-- [ entry#0 ]
    return
})"}
        );
    }

    SECTION("Tuple creation with variable elements") {
        run_mir_test(
            R"(
            let a = 1
            let b = 2
            let tup = (a, b, 3)
            )",
            MIRTestOptions{.expected_output = R"(module
global ::test:::a (var@i32 ::test:::a)
global ::test:::b (var@i32 ::test:::b)
global ::test:::tup (var@(i32, i32, i32) ::test:::tup)

func $script( ) -> void {
  entry#0 <-- [ ]
    store (i32 1) -> (var@i32 ::test:::a)
    store (i32 2) -> (var@i32 ::test:::b)
    load (var@i32 ::test:::a) -> (i32 #0)
    load (var@i32 ::test:::b) -> (i32 #1)
    struct { (i32 #0) (i32 #1) (i32 3) } -> ((i32, i32, i32) #2)
    store ((i32, i32, i32) #2) -> (var@(i32, i32, i32) ::test:::tup)
    jump exit#0
  exit#0 <-- [ entry#0 ]
    return
})"}
        );
    }
}

TEST_CASE("MIR access expressions", "[mir]") {
    SECTION("Tuple access") {
        run_mir_test(
            R"(
            let tup = (1, 2, 3)
            printout tup.0, tup.1, tup.2
            )",
            MIRTestOptions{.expected_output = R"(module
global ::test:::tup (var@(i32, i32, i32) ::test:::tup)

func $script( ) -> void {
  entry#0 <-- [ ]
    store ((i32, i32, i32) { (i32 1) (i32 2) (i32 3) }) -> (var@(i32, i32, i32) ::test:::tup)
    load (var@(i32, i32, i32) ::test:::tup) -> ((i32, i32, i32) #0)
    struct_gep ((i32, i32, i32) #0) (u64 0) -> (anyptr #1)
    load (anyptr #1) -> (i32 #2)
    load (var@(i32, i32, i32) ::test:::tup) -> ((i32, i32, i32) #3)
    struct_gep ((i32, i32, i32) #3) (u64 1) -> (anyptr #4)
    load (anyptr #4) -> (i32 #5)
    load (var@(i32, i32, i32) ::test:::tup) -> ((i32, i32, i32) #6)
    struct_gep ((i32, i32, i32) #6) (u64 2) -> (anyptr #7)
    load (anyptr #7) -> (i32 #8)
    printout (i32 #2) (i32 #5) (i32 #8)
    jump exit#0
  exit#0 <-- [ entry#0 ]
    return
})"}
        );
    }

    SECTION("Object access") {
        run_mir_test(
            R"(
            let p = { x: 1, y: 2 }
            printout p.x, p.y
            )",
            MIRTestOptions{.expected_output = R"(module
global ::test:::p (var@{x: i32, y: i32} ::test:::p)

func $script( ) -> void {
  entry#0 <-- [ ]
    store ({x: i32, y: i32} { (i32 1) (i32 2) }) -> (var@{x: i32, y: i32} ::test:::p)
    load (var@{x: i32, y: i32} ::test:::p) -> ({x: i32, y: i32} #0)
    struct_gep ({x: i32, y: i32} #0) (u64 0) -> (anyptr #1)
    load (anyptr #1) -> (i32 #2)
    load (var@{x: i32, y: i32} ::test:::p) -> ({x: i32, y: i32} #3)
    struct_gep ({x: i32, y: i32} #3) (u64 1) -> (anyptr #4)
    load (anyptr #4) -> (i32 #5)
    printout (i32 #2) (i32 #5)
    jump exit#0
  exit#0 <-- [ entry#0 ]
    return
})"}
        );
    }
}

TEST_CASE("MIR casting", "[mir]") {
    SECTION("SIntToFP cast") {
        run_mir_test(
            R"(
            let x = 5
            let y = x as f32
            )",
            MIRTestOptions{.expected_output = R"(module
global ::test:::x (var@i32 ::test:::x)
global ::test:::y (var@f32 ::test:::y)

func $script( ) -> void {
  entry#0 <-- [ ]
    store (i32 5) -> (var@i32 ::test:::x)
    load (var@i32 ::test:::x) -> (i32 #0)
    cast sinttofp (i32 #0) -> (f32 #1)
    store (f32 #1) -> (var@f32 ::test:::y)
    jump exit#0
  exit#0 <-- [ entry#0 ]
    return
})"}
        );
    }
}

TEST_CASE("MIR sizeof", "[mir]") {
    SECTION("Size of i32") {
        run_mir_test(
            R"(
            let size = sizeof i32
            )",
            MIRTestOptions{.expected_output = R"(module
global ::test:::size (var@u64 ::test:::size)

func $script( ) -> void {
  entry#0 <-- [ ]
    sizeof i32 -> (u64 #0)
    store (u64 #0) -> (var@u64 ::test:::size)
    jump exit#0
  exit#0 <-- [ entry#0 ]
    return
})"}
        );
    }
}

TEST_CASE("MIR block expressions", "[mir]") {
    SECTION("Simple block expression") {
        run_mir_test(
            R"(
            let x = block { yield 5 }
            )",
            MIRTestOptions{.expected_output = R"(module
global ::test:::x (var@i32 ::test:::x)

func $script( ) -> void {
  entry#0 <-- [ ]
    local i32 (var@i32 $yieldval#0)
    store (i32 5) -> (var@i32 $yieldval#0)
    load (var@i32 $yieldval#0) -> (i32 #0)
    store (i32 #0) -> (var@i32 ::test:::x)
    jump exit#0
  exit#0 <-- [ entry#0 ]
    return
})"}
        );
    }
}

TEST_CASE("MIR conditional expressions", "[mir]") {
    SECTION("Simple conditional expression") {
        run_mir_test(
            R"(
            let x = 5
            let y = if x > 0 then 10 else 20
            )",
            MIRTestOptions{.expected_output = R"(module
global ::test:::x (var@i32 ::test:::x)
global ::test:::y (var@i32 ::test:::y)

func $script( ) -> void {
  entry#0 <-- [ ]
    store (i32 5) -> (var@i32 ::test:::x)
    load (var@i32 ::test:::x) -> (i32 #0)
    binary sintgt (i32 #0) (i32 0) -> (bool #1)
    branch (bool #1) ? cond_then#0 : cond_else#0
  exit#0 <-- [ cond_merge#0 ]
    return
  cond_then#0 <-- [ entry#0 ]
    jump cond_merge#0
  cond_else#0 <-- [ entry#0 ]
    jump cond_merge#0
  cond_merge#0 <-- [ cond_then#0 cond_else#0 ]
    phi [cond_then#0: (i32 10)] [cond_else#0: (i32 20)] -> (i32 #2)
    store (i32 #2) -> (var@i32 ::test:::y)
    jump exit#0
})"}
        );
    }
}

TEST_CASE("MIR logical expressions", "[mir]") {
    SECTION("Logical AND") {
        run_mir_test(
            R"(
            let a = true
            let b = false
            let c = a and b
            )",
            MIRTestOptions{.expected_output = R"(module
global ::test:::a (var@bool ::test:::a)
global ::test:::b (var@bool ::test:::b)
global ::test:::c (var@bool ::test:::c)
func $script( ) -> void {
  entry#0 <-- [ ]
    store (bool true) -> (var@bool ::test:::a)
    store (bool false) -> (var@bool ::test:::b)
    load (var@bool ::test:::a) -> (bool #0)
    branch (bool #0) ? logic_rhs#0 : logic_end#0
  exit#0 <-- [ logic_end#0 ]
    return
  logic_rhs#0 <-- [ entry#0 ]
    load (var@bool ::test:::b) -> (bool #1)
    jump logic_end#0
  logic_end#0 <-- [ entry#0 logic_rhs#0 ]
    phi [entry#0: (bool false)] [logic_rhs#0: (bool #1)] -> (bool #2)
    store (bool #2) -> (var@bool ::test:::c)
    jump exit#0
})"}
        );
    }

    SECTION("Multiple logical ANDs") {
        run_mir_test(
            R"(
            printout true and true and true
            )",
            MIRTestOptions{.expected_output = R"(module
func $script( ) -> void {
  entry#0 <-- [ ]
    branch (bool true) ? logic_rhs#1 : logic_end#1
  exit#0 <-- [ logic_end#0 ]
    return
  logic_rhs#0 <-- [ logic_end#1 ]
    jump logic_end#0
  logic_end#0 <-- [ logic_end#1 logic_rhs#0 ]
    phi [logic_end#1: (bool false)] [logic_rhs#0: (bool true)] -> (bool #1)
    printout (bool #1)
    jump exit#0
  logic_rhs#1 <-- [ entry#0 ]
    jump logic_end#1
  logic_end#1 <-- [ entry#0 logic_rhs#1 ]
    phi [entry#0: (bool false)] [logic_rhs#1: (bool true)] -> (bool #0)
    branch (bool #0) ? logic_rhs#0 : logic_end#0
})"}
        );
    }

    SECTION("Logical OR") {
        run_mir_test(
            R"(
            let a = true
            let b = false
            let c = a or b
            )",
            MIRTestOptions{.expected_output = R"(module
global ::test:::a (var@bool ::test:::a)
global ::test:::b (var@bool ::test:::b)
global ::test:::c (var@bool ::test:::c)
func $script( ) -> void {
  entry#0 <-- [ ]
    store (bool true) -> (var@bool ::test:::a)
    store (bool false) -> (var@bool ::test:::b)
    load (var@bool ::test:::a) -> (bool #0)
    branch (bool #0) ? logic_end#0 : logic_rhs#0
  exit#0 <-- [ logic_end#0 ]
    return
  logic_rhs#0 <-- [ entry#0 ]
    load (var@bool ::test:::b) -> (bool #1)
    jump logic_end#0
  logic_end#0 <-- [ entry#0 logic_rhs#0 ]
    phi [entry#0: (bool true)] [logic_rhs#0: (bool #1)] -> (bool #2)
    store (bool #2) -> (var@bool ::test:::c)
    jump exit#0
})"}
        );
    }

    SECTION("Multiple logical ORs") {
        run_mir_test(
            R"(
            printout false or false or true
            )",
            MIRTestOptions{.expected_output = R"(module
func $script( ) -> void {
  entry#0 <-- [ ]
    branch (bool false) ? logic_end#1 : logic_rhs#1
  exit#0 <-- [ logic_end#0 ]
    return
  logic_rhs#0 <-- [ logic_end#1 ]
    jump logic_end#0
  logic_end#0 <-- [ logic_end#1 logic_rhs#0 ]
    phi [logic_end#1: (bool true)] [logic_rhs#0: (bool true)] -> (bool #1)
    printout (bool #1)
    jump exit#0
  logic_rhs#1 <-- [ entry#0 ]
    jump logic_end#1
  logic_end#1 <-- [ entry#0 logic_rhs#1 ]
    phi [entry#0: (bool true)] [logic_rhs#1: (bool false)] -> (bool #0)
    branch (bool #0) ? logic_end#0 : logic_rhs#0
})"}
        );
    }
}

TEST_CASE("MIR alloc and dealloc", "[mir]") {
    SECTION("Basic alloc and dealloc") {
        run_mir_test(
            R"(
            let ptr = alloc i32
            unsafe:
              dealloc ptr
            )",
            MIRTestOptions{.expected_output = R"(module
global ::test:::ptr (var@var@i32 ::test:::ptr)

func $script( ) -> void {
  entry#0 <-- [ ]
    sizeof i32 -> (u64 #0)
    alloc (u64 #0) -> (anyptr #1)
    binary inteq (anyptr #1) (anyptr zerovalue) -> (bool #2)
    branch (bool #2) ? check_alloc_nullptr#0 : check_ok#0
  exit#0 <-- [ check_alloc_nullptr#0 check_ok#0 ]
    return
  check_alloc_nullptr#0 <-- [ entry#0 ]
    panic (str "Memory allocation failed.")
    jump exit#0
  check_ok#0 <-- [ entry#0 ]
    store (anyptr #1) -> (var@var@i32 ::test:::ptr)
    local void (var@void $yieldval#0)
    load (var@var@i32 ::test:::ptr) -> (var@i32 #3)
    dealloc (var@i32 #3)
    load (var@void $yieldval#0) -> (void #4)
    jump exit#0
})"}
        );
    }

    SECTION("Alloc with") {
        run_mir_test(
            R"(
            let ptr = alloc i32 with 5
            unsafe:
              dealloc ptr
            )",
            MIRTestOptions{.expected_output = R"(module
global ::test:::ptr (var@var@i32 ::test:::ptr)
func $script( ) -> void {
  entry#0 <-- [ ]
    sizeof i32 -> (u64 #0)
    alloc (u64 #0) -> (anyptr #1)
    binary inteq (anyptr #1) (anyptr zerovalue) -> (bool #2)
    branch (bool #2) ? check_alloc_nullptr#0 : check_ok#0
  exit#0 <-- [ check_alloc_nullptr#0 check_ok#0 ]
    return
  check_alloc_nullptr#0 <-- [ entry#0 ]
    panic (str "Memory allocation failed.")
    jump exit#0
  check_ok#0 <-- [ entry#0 ]
    store (i32 5) -> (anyptr #1)
    store (anyptr #1) -> (var@var@i32 ::test:::ptr)
    local void (var@void $yieldval#0)
    load (var@var@i32 ::test:::ptr) -> (var@i32 #3)
    dealloc (var@i32 #3)
    load (var@void $yieldval#0) -> (void #4)
    jump exit#0
})"}
        );
    }

    SECTION("Alloc for size of") {
        run_mir_test(
            R"(
            let size = 4
            let ptr = alloc for size of i32
            )",
            MIRTestOptions{.expected_output = R"(module
global ::test:::size (var@i32 ::test:::size)
global ::test:::ptr (var@var@[i32; ?] ::test:::ptr)
func $script( ) -> void {
  entry#0 <-- [ ]
    store (i32 4) -> (var@i32 ::test:::size)
    sizeof i32 -> (u64 #0)
    load (var@i32 ::test:::size) -> (i32 #1)
    cast signext (i32 #1) -> (u64 #2)
    binary sintlt (u64 #2) (u64 0) -> (bool #3)
    branch (bool #3) ? check_negative_size#0 : check_ok#0
  exit#0 <-- [ check_negative_size#0 check_alloc_nullptr#0 check_ok#1 ]
    return
  check_negative_size#0 <-- [ entry#0 ]
    panic (str "Allocation amount expression evaluated to a negative value.")
    jump exit#0
  check_ok#0 <-- [ entry#0 ]
    binary intmul (u64 #0) (u64 #2) -> (u64 #4)
    alloc (u64 #4) -> (anyptr #5)
    binary inteq (anyptr #5) (anyptr zerovalue) -> (bool #6)
    branch (bool #6) ? check_alloc_nullptr#0 : check_ok#1
  check_alloc_nullptr#0 <-- [ check_ok#0 ]
    panic (str "Memory allocation failed.")
    jump exit#0
  check_ok#1 <-- [ check_ok#0 ]
    store (anyptr #5) -> (var@var@[i32; ?] ::test:::ptr)
    jump exit#0
})"}
        );
    }
}

TEST_CASE("MIR loops", "[mir]") {
    SECTION("Simple while loop") {
        run_mir_test(
            R"(
            let var x = 0
            while x < 5 {
                x = x + 1
            }
            )",
            MIRTestOptions{.expected_output = R"(module
global ::test:::x (var@i32 ::test:::x)

func $script( ) -> void {
  entry#0 <-- [ ]
    store (i32 0) -> (var@i32 ::test:::x)
    local void (var@void $breakval#0)
    jump loop_cond#0
  exit#0 <-- [ loop_merge#0 ]
    return
  loop_do#0 <-- [ loop_cond#0 ]
    local void (var@void $yieldval#0)
    load (var@i32 ::test:::x) -> (i32 #2)
    binary intadd (i32 #2) (i32 1) -> (i32 #3)
    store (i32 #3) -> (var@i32 ::test:::x)
    load (var@void $yieldval#0) -> (void #4)
    jump loop_cond#0
  loop_merge#0 <-- [ loop_cond#0 ]
    load (var@void $breakval#0) -> (void #5)
    jump exit#0
  loop_cond#0 <-- [ entry#0 loop_do#0 ]
    load (var@i32 ::test:::x) -> (i32 #0)
    binary sintlt (i32 #0) (i32 5) -> (bool #1)
    branch (bool #1) ? loop_do#0 : loop_merge#0
})"}
        );
    }

    SECTION("While loop with break") {
        run_mir_test(
            R"(
          let x = true
          while x {
              break void
          }
          )",
            MIRTestOptions{.expected_output = R"(module
global ::test:::x (var@bool ::test:::x)

func $script( ) -> void {
  entry#0 <-- [ ]
    store (bool true) -> (var@bool ::test:::x)
    local void (var@void $breakval#0)
    jump loop_cond#0
  exit#0 <-- [ loop_merge#0 ]
    return
  loop_do#0 <-- [ loop_cond#0 ]
    local void (var@void $yieldval#0)
    store (void void) -> (var@void $breakval#0)
    jump loop_merge#0
  loop_merge#0 <-- [ loop_cond#0 loop_do#0 ]
    load (var@void $breakval#0) -> (void #2)
    jump exit#0
  loop_cond#0 <-- [ entry#0 unreachable#0 ]
    load (var@bool ::test:::x) -> (bool #0)
    branch (bool #0) ? loop_do#0 : loop_merge#0
  unreachable#0 <-- [ ]
    load (var@void $yieldval#0) -> (void #1)
    jump loop_cond#0
})"}
        );
    }

    SECTION("While loop with continue") {
        run_mir_test(
            R"(
          let x = true
          while x {
              continue
          }
          )",
            MIRTestOptions{.expected_output = R"(module
global ::test:::x (var@bool ::test:::x)

func $script( ) -> void {
  entry#0 <-- [ ]
    store (bool true) -> (var@bool ::test:::x)
    local void (var@void $breakval#0)
    jump loop_cond#0
  exit#0 <-- [ loop_merge#0 ]
    return
  loop_do#0 <-- [ loop_cond#0 ]
    local void (var@void $yieldval#0)
    jump loop_cond#0
  loop_merge#0 <-- [ loop_cond#0 ]
    load (var@void $breakval#0) -> (void #2)
    jump exit#0
  loop_cond#0 <-- [ entry#0 loop_do#0 unreachable#0 ]
    load (var@bool ::test:::x) -> (bool #0)
    branch (bool #0) ? loop_do#0 : loop_merge#0
  unreachable#0 <-- [ ]
    load (var@void $yieldval#0) -> (void #1)
    jump loop_cond#0
})"}
        );
    }

    SECTION("Simple do-while loop") {
        run_mir_test(
            R"(
            let var x = 0
            do {
                x = x + 1
            } while x < 5
            )",
            MIRTestOptions{.expected_output = R"(module
global ::test:::x (var@i32 ::test:::x)

func $script( ) -> void {
  entry#0 <-- [ ]
    store (i32 0) -> (var@i32 ::test:::x)
    local void (var@void $breakval#0)
    jump loop_do#0
  exit#0 <-- [ loop_merge#0 ]
    return
  loop_do#0 <-- [ entry#0 loop_cond#0 ]
    local void (var@void $yieldval#0)
    load (var@i32 ::test:::x) -> (i32 #2)
    binary intadd (i32 #2) (i32 1) -> (i32 #3)
    store (i32 #3) -> (var@i32 ::test:::x)
    load (var@void $yieldval#0) -> (void #4)
    jump loop_cond#0
  loop_merge#0 <-- [ loop_cond#0 ]
    load (var@void $breakval#0) -> (void #5)
    jump exit#0
  loop_cond#0 <-- [ loop_do#0 ]
    load (var@i32 ::test:::x) -> (i32 #0)
    binary sintlt (i32 #0) (i32 5) -> (bool #1)
    branch (bool #1) ? loop_do#0 : loop_merge#0
})"}
        );
    }
}

TEST_CASE("MIR functions", "[mir]") {
    SECTION("Simple function definition") {
        run_mir_test(
            R"(
            func add(a: i32, b: i32) -> i32 {
                return a + b
            }
            )",
            MIRTestOptions{.expected_output = R"(module
func $script( ) -> void {
  entry#0 <-- [ ]
    jump exit#0
  exit#0 <-- [ entry#0 ]
    return
}
func ::test:::add$1( (var@i32 ::test:::0::a) (var@i32 ::test:::0::b) ) -> i32 {
  entry#1 <-- [ ]
    local i32 (var@i32 $yieldval#0)
    load (var@i32 ::test:::0::a) -> (i32 #0)
    load (var@i32 ::test:::0::b) -> (i32 #1)
    binary intadd (i32 #0) (i32 #1) -> (i32 #2)
    store (i32 #2) -> (var@i32 $returnval#0)
    jump exit#1
  exit#1 <-- [ entry#1 unreachable#0 ]
    return
  unreachable#0 <-- [ ]
    load (var@i32 $yieldval#0) -> (i32 #3)
    jump exit#1
})"}
        );
    }
}
