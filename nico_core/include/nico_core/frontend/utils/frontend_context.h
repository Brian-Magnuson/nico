#ifndef NICO_CORE_FRONTEND_CONTEXT_H
#define NICO_CORE_FRONTEND_CONTEXT_H

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/Module.h>
#include <llvm/Target/TargetMachine.h>

#include "nico_core/frontend/utils/ast_node.h"
#include "nico_core/frontend/utils/mir.h"
#include "nico_core/frontend/utils/nodes.h"
#include "nico_core/frontend/utils/symbol_tree.h"
#include "nico_core/shared/compile_mode.h"
#include "nico_core/shared/config.h"
#include "nico_core/shared/ir_module_context.h"
#include "nico_core/shared/status.h"
#include "nico_core/shared/target_utils.h"
#include "nico_core/shared/token.h"

namespace nico {

/**
 * @brief A front end context, which contains the current status, AST, and
 * symbol tree.
 */
class FrontendContext : public std::enable_shared_from_this<FrontendContext> {
    /**
     * @brief A private struct used to restrict access to constructors.
     */
    struct Private {
        explicit Private() = default;
    };

    // A counter for generating unique script function names in REPL mode. This
    // is used to avoid name collisions when the user submits multiple REPL
    // inputs that define a script function.
    int repl_counter = 0;

public:
    // The current status of the front end.
    Status status = Status::OK;
    // The compile mode for this front end.
    CompileMode compile_mode = CompileMode::None;
    // The file being compiled.
    std::shared_ptr<CodeFile> file;
    // The name of the Nico module.
    std::string module_name;
    // The tokens scanned from the last input.
    std::vector<std::shared_ptr<Token>> scanned_tokens;
    // The AST containing all statements processed so far.
    std::vector<std::shared_ptr<Stmt>> stmts;
    // The module statement, if any, in the AST.
    std::optional<std::shared_ptr<Stmt::Module>> module_stmt;
    // Whether this context is for the start module. This is used to determine
    // whether to emit a main function in the IR module.
    bool is_start_module = false;
    // The module node in the symbol tree corresponding to the module for this
    // context.
    std::weak_ptr<Node::Module> module_node;
    // The MIR module generated from the AST.
    std::shared_ptr<MIRModule> mir_module;
    // The number of statements at the beginning of `stmts` that have been
    // type-checked and converted to LLVM IR.
    size_t stmts_processed = 0;
    // The symbol tree used for type checking.
    std::shared_ptr<SymbolTree> symbol_tree;
    // The LLVM module and context used for code generation.
    IRModuleContext mod_ctx;

    FrontendContext(Private) {}

    /**
     * @brief Creates a new front end context.
     *
     * @param file The file to compile.
     * @param compile_mode The compile mode to use for the context. Default is
     * `CompileMode::None`.
     * @return A shared pointer to the newly created front end context.
     */
    static std::shared_ptr<FrontendContext> create(
        std::shared_ptr<CodeFile> file,
        CompileMode compile_mode = CompileMode::None
    ) {
        auto context = std::make_shared<FrontendContext>(Private());
        context->status = Status::OK;
        context->compile_mode = compile_mode;
        context->file = file;
        context->module_name = string_to_identifier(
            std::filesystem::path(file->path_string).stem().string()
        );
        context->scanned_tokens.clear();
        context->stmts.clear();
        context->mir_module = MIRModule::create();
        context->stmts_processed = 0;

        std::unique_ptr<llvm::TargetMachine> target_machine =
            target_utils::create_target_machine().value_or(nullptr);
        if (!target_machine) {
            // Error is already emitted to diagnostics.
            context->status = Status::ErrorFatal;
            return context;
        }

        llvm::DataLayout data_layout = target_machine->createDataLayout();
        context->symbol_tree = std::make_shared<SymbolTree>(data_layout);

        context->mod_ctx.initialize(
            context->module_name,
            std::move(target_machine)
        );

        return context;
    }

    /**
     * @brief Sets the code file for the frontend context for the next REPL
     * iteration.
     *
     * @param file The new code file to use.
     */
    void set_code_file_for_next_repl_iteration(std::shared_ptr<CodeFile> file) {
        status = Status::OK;
        this->file = file;
        std::string module_name = string_to_identifier(
            std::filesystem::path(file->path_string).stem().string()

        );
        this->module_name = std::string(module_name);
        // We unseal the module node so that we can add new symbols to it in the
        // next REPL iteration.
        module_node.lock()->is_sealed = false;
        repl_counter++;

        std::unique_ptr<llvm::TargetMachine> target_machine =
            target_utils::create_target_machine().value_or(nullptr);
        if (!target_machine) {
            // Error is already emitted to diagnostics.
            status = Status::ErrorFatal;
            return;
        }
        symbol_tree->current_scope = symbol_tree->root_scope;
        mod_ctx.initialize(module_name, std::move(target_machine));
    }

    /**
     * @brief Sets the name of the module in the frontend context and the IR
     * module.
     *
     * @param module_name The new name for the module.
     */
    void set_module_name(std::string_view module_name) {
        this->module_name = std::string(module_name);
        mod_ctx.set_module_name(module_name);
    }

    /**
     * @brief Get the symbol of the module node in the frontend context.
     *
     * @return std::string A string representing the symbol of the module node.
     */
    std::string get_module_symbol() const {
        if (module_node.expired()) {
            panic("Module node does not exist in symbol tree.");
        }
        return module_node.lock()->symbol;
    }

    /**
     * @brief Get the symbol of the script function in the frontend context.
     *
     * The script function doesn't have its own node in the symbol tree, but its
     * symbol must remain unique. This function provides the symbol for the
     * script function based on the module symbol.
     * The REPL counter will also be appended to the symbol when compile mode is
     * REPL to ensure uniqueness across multiple REPL submissions.
     *
     * @return std::string A string representing the symbol of the script
     * function.
     */
    std::string get_script_fn_symbol() const {
        std::string symbol = get_module_symbol() + ":::" +
                             std::string(nico::config::default_script_fn_name);
        if (compile_mode == CompileMode::REPL) {
            symbol += "_" + std::to_string(repl_counter);
        }
        return symbol;
    }

    /**
     * @brief Marks all statements in the AST as processed.
     *
     * A statement is only considered processed if it has been visited by the
     * code generator.
     */
    void commit() { stmts_processed = stmts.size(); }

    /**
     * @brief Rolls back the context to the last committed state.
     *
     * This will discard any unprocessed statements in the AST.
     */
    void rollback() { stmts.resize(stmts_processed); }
};

} // namespace nico

#endif // NICO_CORE_FRONTEND_CONTEXT_H
