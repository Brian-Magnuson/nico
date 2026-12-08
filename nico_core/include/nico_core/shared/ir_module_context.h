#ifndef NICO_CORE_IR_MODULE_CONTEXT_H
#define NICO_CORE_IR_MODULE_CONTEXT_H

#include <memory>
#include <string>
#include <string_view>

#include <llvm/IR/DataLayout.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/Module.h>
#include <llvm/Support/FileSystem.h>
#include <llvm/Target/TargetMachine.h>

#include "nico_core/shared/utils.h"

namespace nico {

/**
 * @brief A safe wrapper around an LLVM context, module, and target machine.
 *
 * This class is move only. It cannot be copied.
 *
 * LLVM Contexts and modules are very closely related and are sensitive to
 * destruction order. This class ensures that the module is always destroyed
 * before the context, preventing potential segmentation faults.
 */
class IRModuleContext {
public:
    // The LLVM context used to generate the module.
    std::unique_ptr<llvm::LLVMContext> llvm_context;
    // The LLVM Module that will be generated.
    std::unique_ptr<llvm::Module> ir_module;
    // The target machine for code generation.
    std::unique_ptr<llvm::TargetMachine> target_machine;

    IRModuleContext()
        : llvm_context(nullptr), ir_module(nullptr) {}

    IRModuleContext(IRModuleContext&& other) {
        ir_module = nullptr;
        llvm_context = std::move(other.llvm_context);
        ir_module = std::move(other.ir_module);
        target_machine = std::move(other.target_machine);
    }
    IRModuleContext(const IRModuleContext&) = delete;

    IRModuleContext& operator=(IRModuleContext&& other) {
        if (this != &other) {
            ir_module = nullptr;
            llvm_context = std::move(other.llvm_context);
            ir_module = std::move(other.ir_module);
            target_machine = std::move(other.target_machine);
        }
        return *this;
    }
    IRModuleContext& operator=(const IRModuleContext&) = delete;

    ~IRModuleContext() {
        // Note: The order of destruction is important here. The module must be
        // destroyed before the context.
        ir_module = nullptr;
        llvm_context = nullptr;
        target_machine = nullptr;
    }

    /**
     * @brief Initialize an IRModuleContext with a new LLVM context and module.
     *
     * @param module_name The name of the module.
     * @param target_machine (Requires move) The target machine for code
     * generation.
     */
    void initialize(
        std::string_view module_name,
        std::unique_ptr<llvm::TargetMachine>&& target_machine
    ) {
        // The module must be destroyed before the context, so we set it to
        // nullptr first to ensure the correct destruction order in case of an
        // exception.
        ir_module = nullptr;
        llvm_context = std::make_unique<llvm::LLVMContext>();
        ir_module = std::make_unique<llvm::Module>(
            std::string(module_name),
            *llvm_context
        );
        this->target_machine = std::move(target_machine);

        ir_module->setDataLayout(this->target_machine->createDataLayout());
    }

    /**
     * @brief Sets the name of the IR module.
     *
     * @param module_name The new name for the IR module.
     */
    void set_module_name(std::string_view module_name) {
        if (ir_module == nullptr) {
            panic("IRModuleContext is not initialized.");
        }
        ir_module->setModuleIdentifier(std::string(module_name));
    }
};

} // namespace nico

#endif // NICO_CORE_IR_MODULE_CONTEXT_H
