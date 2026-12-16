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

public:
    // The current status of the front end.
    VariantStatus status = Status::Ok();
    // The compile mode for this front end.
    CompileMode compile_mode = CompileMode::None;
    // The file being compiled.
    std::shared_ptr<CodeFile> file;
    // The name of the Nico module.
    std::string module_name;
    // The name of the main function generated in the module.
    std::string main_fn_name;
    // The name to use for script functions generated in the module.
    std::string script_fn_name;
    // The tokens scanned from the last input.
    std::vector<std::shared_ptr<Token>> scanned_tokens;
    // The AST containing all statements processed so far.
    std::vector<std::shared_ptr<Stmt>> stmts;
    // The module statement, if any, in the AST.
    std::optional<std::shared_ptr<Stmt::Module>> module_stmt;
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
        context->status = Status::Ok();
        context->compile_mode = compile_mode;
        context->file = file;
        context->module_name = string_to_identifier(
            std::filesystem::path(file->path_string).stem().string()
        );
        context->main_fn_name =
            (compile_modes::uses_jit(compile_mode) ? "$" : "") +
            std::string(nico::config::default_main_fn_name);

        context->script_fn_name = nico::config::default_script_fn_name;
        context->scanned_tokens.clear();
        context->stmts.clear();
        context->mir_module = MIRModule::create();
        context->stmts_processed = 0;

        std::unique_ptr<llvm::TargetMachine> target_machine =
            target_utils::create_target_machine().value_or(nullptr);
        if (!target_machine) {
            // Error is already emitted to diagnostics.
            context->status = Status::Error();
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
     * @brief Sets the code file for the frontend context.
     *
     * @param file The new code file to use.
     */
    void set_code_file(std::shared_ptr<CodeFile> file) {
        this->file = file;
        std::string module_name = string_to_identifier(
            std::filesystem::path(file->path_string).stem().string()

        );
        set_module_name(module_name);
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
