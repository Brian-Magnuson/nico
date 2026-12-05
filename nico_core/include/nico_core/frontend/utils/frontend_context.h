#ifndef NICO_CORE_FRONTEND_CONTEXT_H
#define NICO_CORE_FRONTEND_CONTEXT_H

#include <memory>
#include <string>
#include <vector>

#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/Module.h>

#include "nico_core/frontend/utils/mir.h"
#include "nico_core/frontend/utils/nodes.h"
#include "nico_core/frontend/utils/symbol_tree.h"
#include "nico_core/shared/compile_mode.h"
#include "nico_core/shared/config.h"
#include "nico_core/shared/ir_module_context.h"
#include "nico_core/shared/status.h"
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
    // The tokens scanned from the last input.
    std::vector<std::shared_ptr<Token>> scanned_tokens;
    // The AST containing all statements processed so far.
    std::vector<std::shared_ptr<Stmt>> stmts;
    // The MIR module generated from the AST.
    std::shared_ptr<MIRModule> mir_module;
    // The number of statements at the beginning of `stmts` that have been
    // type-checked and converted to LLVM IR.
    size_t stmts_processed = 0;
    // The symbol tree used for type checking.
    std::shared_ptr<SymbolTree> symbol_tree;
    // The name of the Nico module.
    std::string module_name;
    // The LLVM module and context used for code generation.
    IRModuleContext mod_ctx;
    // The name of the main function generated in the module.
    std::string main_fn_name;
    // The name to use for script functions generated in the module.
    std::string script_fn_name;

    FrontendContext(Private) {}

    /**
     * @brief Creates a new front end context.
     *
     * @param compile_mode The compile mode to use for the context. Default is
     * `CompileMode::None`.
     * @return A shared pointer to the newly created front end context.
     */
    static std::shared_ptr<FrontendContext> create(
        std::shared_ptr<CodeFile> file,
        CompileMode compile_mode = CompileMode::None
    ) {
        auto context = std::make_shared<FrontendContext>(Private());
        context->file = file;

        context->initialize(compile_mode);

        std::string module_name = string_to_identifier(
            std::filesystem::path(file->path_string).stem().string()
        );
        context->mod_ctx.initialize(module_name);
        context->set_module_name(module_name);
        return context;
    }

    /**
     * @brief Initialize the front end context with a new LLVM context and
     * module.
     *
     * Can also be used to reset the context to its initial state.
     *
     * @param compile_mode The compile mode to use for the context. Default is
     * `CompileMode::None`.
     */
    void initialize(CompileMode compile_mode = CompileMode::None) {
        status = Status::Ok();
        this->compile_mode = compile_mode;
        scanned_tokens.clear();
        stmts.clear();
        mir_module = MIRModule::create();
        module_name = std::string(nico::config::default_module_name);
        // TODO: Use a better way to initialize the module name.
        stmts_processed = 0;
        mod_ctx.initialize(module_name);
        symbol_tree = std::make_shared<SymbolTree>(shared_from_this());

        main_fn_name = (compile_modes::uses_jit(compile_mode) ? "$" : "") +
                       std::string(nico::config::default_main_fn_name);

        script_fn_name = nico::config::default_script_fn_name;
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
