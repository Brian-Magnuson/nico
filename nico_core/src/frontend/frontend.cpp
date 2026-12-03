#include "nico_core/frontend/frontend.h"

#include "nico_core/frontend/components/code_generator.h"
#include "nico_core/frontend/components/global_checker.h"
#include "nico_core/frontend/components/lexer.h"
#include "nico_core/frontend/components/local_checker.h"
#include "nico_core/frontend/components/parser.h"
#include "nico_core/shared/status.h"
#include "nico_core/shared/utils.h"

namespace nico {

std::shared_ptr<FrontendContext>&
Frontend::compile(const std::shared_ptr<CodeFile>& file) {
    std::string module_name = string_to_identifier(
        std::filesystem::path(file->path_string).stem().string()
    );
    context->mod_ctx.initialize(module_name);
    context->set_module_name(module_name);

    bool repl_mode = compile_mode == CompileMode::REPL;

    Lexer::scan(context, file, repl_mode);
    if (!IS_VARIANT(context->status, Status::Ok))
        return context;

    Parser::parse(context, repl_mode);
    if (!IS_VARIANT(context->status, Status::Ok))
        return context;

    GlobalChecker::check(context, repl_mode);
    if (!IS_VARIANT(context->status, Status::Ok))
        return context;

    LocalChecker::check(context, repl_mode);
    if (!IS_VARIANT(context->status, Status::Ok))
        return context;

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

    return context;
}

} // namespace nico
