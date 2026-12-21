#include "nico_core/frontend/frontend.h"

#include "nico_core/frontend/components/code_generator.h"
#include "nico_core/frontend/components/global_checker.h"
#include "nico_core/frontend/components/lexer.h"
#include "nico_core/frontend/components/local_checker.h"
#include "nico_core/frontend/components/parser.h"
#include "nico_core/shared/status.h"

namespace nico {

void Frontend::compile(std::shared_ptr<FrontendContext>& context) {
    Lexer::scan(context);
    if (context->status != Status::OK)
        return;

    Parser::parse(context);
    if (context->status != Status::OK)
        return;

    GlobalChecker::check(context);
    if (context->status != Status::OK)
        return;

    LocalChecker::check(context);
    if (context->status != Status::OK)
        return;

    if (context->compile_mode == CompileMode::REPL) {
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
