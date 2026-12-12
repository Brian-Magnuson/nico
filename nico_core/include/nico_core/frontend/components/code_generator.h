#ifndef NICO_CORE_CODE_GENERATOR_H
#define NICO_CORE_CODE_GENERATOR_H

#include <any>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>

#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/Module.h>

#include "nico_core/frontend/utils/ast_node.h"
#include "nico_core/frontend/utils/control_stack.h"
#include "nico_core/frontend/utils/frontend_context.h"
#include "nico_core/shared/ir_module_context.h"
#include "nico_core/shared/token.h"

namespace nico {

/**
 * @brief A class to perform LLVM code generation.
 *
 * This class assumes that the AST has been type-checked.
 * It does not perform type-checking, it does not check for memory safety, and
 * it does not check for undefined behavior.
 */
class CodeGenerator : public Stmt::Visitor, public Expr::Visitor {
    // A static counter for generating unique names in REPL mode.
    static int repl_counter;

    // The LLVM module and context used for code generation.
    IRModuleContext mod_ctx;
    // A flag to indicate whether IR should be printed just before verification.
    const bool ir_printing_enabled = false;
    // A flag to indicate whether panic is recoverable.
    // Can be set to true when testing panics.
    const bool panic_recoverable = false;
    // A flag to indicate whether we are generating code in REPL mode.
    const bool repl_mode = false;

    // The IR builder used to generate the IR; always set the insertion point
    // before using it.
    std::unique_ptr<llvm::IRBuilder<>> builder;
    // A map of global string variables created in the module. This is used to
    // avoid creating duplicate global string variables.
    std::unordered_map<std::string, llvm::GlobalVariable*> global_string_map;

    // A linked list of blocks for tracking control flow.
    ControlStack control_stack;

    CodeGenerator(
        IRModuleContext&& mod_ctx,
        bool ir_printing_enabled,
        bool panic_recoverable,
        bool repl_mode
    );

    /**
     * @brief Adds Nico runtime functions that are useful for code generation.
     *
     * Nico runtime functions are defined in the `nico_rt` library.
     */
    void add_c_functions();

    /**
     * @brief Gets a global string variable for the given string.
     *
     * If the string does not yet exist in the module, it will be created using
     * `llvm::IRBuilderBase::CreateGlobalString`.
     * If the string already exists, the existing global variable will be
     * returned.
     * This allows us to reuse global string variables and avoid creating
     * duplicates.
     *
     * @param str The string to get or create a global variable for.
     * @return llvm::GlobalVariable* The global variable for the string.
     */
    llvm::GlobalVariable* get_global_string(std::string_view str);

    /**
     * @brief Adds a panic call to the generated code.
     *
     * During a panic, the program will print a special error message.
     * If panic_recoverable is enabled, the `$panicking` variable will be set to
     * true and the program will jump to all exit blocks. Otherwise, the program
     * will call `nico_rt_abort` to terminate.
     *
     * @param message_fmt_string The format string for the error message to pass
     * to the `panic` function.
     * @param message_fmt_args The arguments for the format string.
     * @param location The location in the source code where the panic occurs,
     */
    void add_panic(
        std::string_view message_fmt_string,
        std::vector<llvm::Value*> message_fmt_args,
        const Location& location
    );

    /**
     * @brief Adds a panic call to the generated code.
     *
     * Effectively the same as the other `add_panic` function, but without
     * format string arguments. This is useful for simple panic messages that do
     * not require formatting.
     *
     * During a panic, the program will print a special error message.
     * If panic_recoverable is enabled, the `$panicking` variable will be set to
     * true and the program will jump to all exit blocks. Otherwise, the program
     * will call `nico_rt_abort` to terminate.
     *
     * @param message The error message to pass to the `panic` function.
     * @param location The location in the source code where the panic occurs,
     * used for the panic message.
     */
    void add_panic(std::string_view message, const Location& location);

    /**
     * @brief Adds a runtime check for division by zero.
     *
     * This check generates code to compare the divisor against zero. If the
     * divisor is zero, the program will abort with an error message.
     *
     * @param divisor The divisor value to check.
     * @param location The location in the source code where the division
     * occurs, used for the panic message.
     */
    void add_div_zero_check(llvm::Value* divisor, const Location& location);

    /**
     * @brief Adds a runtime check for array bounds.
     *
     * This check generates code to verify that the given index is between 0
     * and array_size - 1 (inclusive). If the index is out of bounds, the
     * program will abort with an error message.
     *
     * @param index The index value to check.
     * @param array_size The size of the array being accessed.
     * @param location The location in the source code where the array access
     * occurs, used for the panic message.
     */
    void add_array_bounds_check(
        llvm::Value* index, size_t array_size, const Location& location
    );

    /**
     * @brief Adds a runtime check for when alloc expression yields a null
     * pointer.
     *
     * Alloc expressions are based on the C `malloc` function, which returns a
     * null pointer when memory allocation fails. This check generates code to
     * verify that the pointer returned by the alloc expression is not null.
     *
     * @param ptr The value to check.
     * @param location The location in the source code where the null pointer
     * may occur.
     */
    void add_alloc_nullptr_check(llvm::Value* ptr, const Location& location);

    /**
     * @brief Adds a runtime check for negative allocation sizes.
     *
     * Users can write `alloc for` followed by a size expression. This check
     * ensures that the size expression does not evaluate to a negative value.
     * If it does, the program will abort with an error message.
     *
     * @param size The size value to check.
     * @param location The location in the source code where the allocation
     * occurs.
     */
    void
    add_negative_alloc_size_check(llvm::Value* size, const Location& location);

    std::any visit(Stmt::Expression* stmt) override;
    std::any visit(Stmt::Let* stmt) override;
    std::any visit(Stmt::Static* stmt) override;
    std::any visit(Stmt::Func* stmt) override;
    std::any visit(Stmt::Print* stmt) override;
    std::any visit(Stmt::Dealloc* stmt) override;
    std::any visit(Stmt::Panic* stmt) override;
    std::any visit(Stmt::Pass* stmt) override;
    std::any visit(Stmt::Yield* stmt) override;
    std::any visit(Stmt::Continue* stmt) override;
    std::any visit(Stmt::Module* stmt) override;
    std::any visit(Stmt::Namespace* stmt) override;
    std::any visit(Stmt::ExternBlock* stmt) override;
    std::any visit(Stmt::TypeDef* stmt) override;
    std::any visit(Stmt::StructDef* stmt) override;
    std::any visit(Stmt::Field* stmt) override;
    std::any visit(Stmt::Eof* stmt) override;

    std::any visit(Expr::Assign* expr, bool as_lvalue) override;
    std::any visit(Expr::Logical* expr, bool as_lvalue) override;
    std::any visit(Expr::Binary* expr, bool as_lvalue) override;
    std::any visit(Expr::Unary* expr, bool as_lvalue) override;
    std::any visit(Expr::Address* expr, bool as_lvalue) override;
    std::any visit(Expr::Deref* expr, bool as_lvalue) override;
    std::any visit(Expr::Cast* expr, bool as_lvalue) override;
    std::any visit(Expr::Access* expr, bool as_lvalue) override;
    std::any visit(Expr::Subscript* expr, bool as_lvalue) override;
    std::any visit(Expr::Call* expr, bool as_lvalue) override;
    std::any visit(Expr::SizeOf* expr, bool as_lvalue) override;
    std::any visit(Expr::Alloc* expr, bool as_lvalue) override;
    std::any visit(Expr::NewInst* expr, bool as_lvalue) override;
    std::any visit(Expr::NameRef* expr, bool as_lvalue) override;
    std::any visit(Expr::Literal* expr, bool as_lvalue) override;
    std::any visit(Expr::Tuple* expr, bool as_lvalue) override;
    std::any visit(Expr::Array* expr, bool as_lvalue) override;
    std::any visit(Expr::Object* expr, bool as_lvalue) override;
    std::any visit(Expr::Block* expr, bool as_lvalue) override;
    std::any visit(Expr::Conditional* expr, bool as_lvalue) override;
    std::any visit(Expr::Loop* expr, bool as_lvalue) override;

    /**
     * @brief Verify the generated LLVM IR for correctness.
     *
     * This method uses LLVM's built-in verification to check the generated IR
     * for correctness.
     *
     * @return True if the IR is valid, false otherwise.
     */
    bool verify_ir();

    /**
     * @brief Generates the preamble for the LLVM IR module, including runtime
     * functions.
     *
     * The preamble includes declarations that are included for every Nico
     * program, such as the runtime functions and special global variables.
     *
     * @param context The front end context containing the AST to generate IR
     * for.
     */
    void generate_preamble(const std::shared_ptr<FrontendContext>& context);

    /**
     * @brief Generates the LLVM IR for the script function.
     *
     * All of the AST statements in the context are processed here.
     *
     * In our programming language, code is executed from the top level
     * instead of an explicit "main" function. Internally, this code is put
     * into a special function called the script function, which can be
     * called to "run" the code.
     *
     * @param context The front end context containing the AST to generate
     * IR.
     * @param script_fn_name The name of the script function to generate.
     */
    void generate_script_func(
        const std::shared_ptr<FrontendContext>& context,
        std::string_view script_fn_name
    );

    /**
     * @brief Generates the LLVM IR for the main function.
     *
     * The main function is a special function that serves as the entry point
     * for the executable. Internally, it calls the script function to execute
     * the top-level code.
     *
     * The main function always has the type `i32 (i32, ptr)`.
     * It may be named "main" or something else.
     *
     * @param script_fn_name The name of the script function to call from main.
     * Should be the same as the name used in the call to generate_script.
     * @param main_fn_name The name of the main function.
     */
    void generate_main_func(
        std::string_view script_fn_name, std::string_view main_fn_name
    );

public:
    /**
     * @brief Generates the LLVM IR for an executable module from the given
     * front end context.
     *
     * Use only for AOT and JIT compilation modes. For REPL mode, use
     * `generate_repl_ir`.
     *
     * Once code generation is complete, the generated module and context
     * will be moved into the provided front end context. If code generation
     * fails, this function will panic. Ensure code is correct before calling
     * this function.
     *
     * If ir_printing_enabled is true, the generated IR will be printed to the
     * console just before verification. Useful for debugging.
     *
     * If panic_recoverable is true, the generated code will use exceptions for
     * panics.
     *
     * If require_verification is true, the generated IR will be verified for
     * correctness. If verification fails, this function will panic.
     *
     * @param context The front end context containing the AST to generate IR
     * for.
     * @param ir_printing_enabled Whether to print the generated IR before
     * verification. Defaults to false.
     * @param panic_recoverable Whether to make panics recoverable using
     * exceptions. Defaults to false.
     * @param require_verification Whether to verify the generated IR.
     * Defaults to true.
     */
    static void generate_exe_ir(
        std::shared_ptr<FrontendContext>& context,
        bool ir_printing_enabled = false,
        bool panic_recoverable = false,
        bool require_verification = true
    );

    /**
     * @brief Generates the LLVM IR for a REPL submission from the given
     * front end context.
     *
     * Use only for REPL mode. For other compilation modes, use
     * `generate_exe_ir`.
     *
     * Once code generation is complete, the generated module and context
     * will be moved into the provided front end context. If code generation
     * fails, this function will panic. Ensure code is correct before calling
     * this function.
     *
     * If ir_printing_enabled is true, the generated IR will be printed to the
     * console just before verification. Useful for debugging.
     *
     * @param context The front end context containing the AST to generate IR
     * for.
     * @param ir_printing_enabled Whether to print the generated IR before
     * verification. Defaults to false.
     * @param require_verification Whether to verify the generated IR.
     * Defaults to true.
     */
    static void generate_repl_ir(
        std::shared_ptr<FrontendContext>& context,
        bool ir_printing_enabled = false,
        bool require_verification = true
    );
};

} // namespace nico

#endif // NICO_CORE_CODE_GENERATOR_H
