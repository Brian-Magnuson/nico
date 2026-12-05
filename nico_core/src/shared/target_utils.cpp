#include "nico_core/shared/target_utils.h"

#include <string>

#include <llvm/MC/TargetRegistry.h>
#include <llvm/Support/TargetSelect.h>
#include <llvm/TargetParser/Host.h>

#include "nico_core/shared/diagnostics.h"

namespace nico::target_utils {

std::optional<std::unique_ptr<llvm::TargetMachine>> create_target_machine() {
    auto target_triple = llvm::sys::getDefaultTargetTriple();
    llvm::InitializeNativeTarget();
    llvm::InitializeNativeTargetAsmParser();
    llvm::InitializeNativeTargetAsmPrinter();

    std::string error;
    auto target = llvm::TargetRegistry::lookupTarget(target_triple, error);
    if (!target) {
        Diagnostics::inst().emit_error(
            Err::CannotLookupTarget,
            "Failed to lookup target: " + error
        );
        return std::nullopt;
    }

    auto cpu = "generic";
    auto features = "";
    llvm::TargetOptions options;
    std::unique_ptr<llvm::TargetMachine> target_machine =
        std::unique_ptr<llvm::TargetMachine>(target->createTargetMachine(
            target_triple,
            cpu,
            features,
            options,
            llvm::Reloc::PIC_
        ));

    if (!target_machine) {
        Diagnostics::inst().emit_error(
            Err::CannotCreateTargetMachine,
            "Failed to create target machine for triple: " + target_triple
        );
        return std::nullopt;
    }

    return target_machine;
}

} // namespace nico::target_utils
