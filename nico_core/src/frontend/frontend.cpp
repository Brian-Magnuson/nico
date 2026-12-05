#include "nico_core/frontend/frontend.h"

#include "nico_core/frontend/components/code_generator.h"
#include "nico_core/frontend/components/global_checker.h"
#include "nico_core/frontend/components/lexer.h"
#include "nico_core/frontend/components/local_checker.h"
#include "nico_core/frontend/components/parser.h"
#include "nico_core/shared/status.h"
#include "nico_core/shared/utils.h"

namespace nico {

void Frontend::compile(
    const std::shared_ptr<CodeFile>& file,
    std::shared_ptr<FrontendContext>& context
) {
    std::string module_name = string_to_identifier(
        std::filesystem::path(file->path_string).stem().string()
    );
    context->mod_ctx.initialize(module_name);
    context->set_module_name(module_name);

    bool repl_mode = context->compile_mode == CompileMode::REPL;
    // TODO: We shouldn't need to pass repl_mode to these functions if it can be
    // determined from the context. Refactor later.

    Lexer::scan(context, file, repl_mode);
    if (!IS_VARIANT(context->status, Status::Ok))
        return;

    Parser::parse(context, repl_mode);
    if (!IS_VARIANT(context->status, Status::Ok))
        return;

    GlobalChecker::check(context, repl_mode);
    if (!IS_VARIANT(context->status, Status::Ok))
        return;

    LocalChecker::check(context, repl_mode);
    if (!IS_VARIANT(context->status, Status::Ok))
        return;

    if (repl_mode) {
        CodeGenerator::generate_repl_ir(context, ir_printing_enabled);
    }
    else {
        CodeGenerator::generate_exe_ir(
            context,
            ir_printing_enabled,
            panic_recoverable
        );
    }

    context->commit();

    return;
}

} // namespace nico
