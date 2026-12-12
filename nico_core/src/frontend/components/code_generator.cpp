#include "nico_core/frontend/components/code_generator.h"

#include <string_view>

#include <llvm/IR/BasicBlock.h>
#include <llvm/IR/Function.h>
#include <llvm/IR/Verifier.h>

#include "nico_core/frontend/utils/type_node.h"
#include "nico_core/shared/config.h"
#include "nico_core/shared/status.h"
#include "nico_core/shared/utils.h"

namespace nico {

int CodeGenerator::repl_counter = 0;

CodeGenerator::CodeGenerator(
    IRModuleContext&& mod_ctx,
    bool ir_printing_enabled,
    bool panic_recoverable,
    bool repl_mode
)
    : mod_ctx(std::move(mod_ctx)),
      ir_printing_enabled(ir_printing_enabled),
      panic_recoverable(panic_recoverable),
      repl_mode(repl_mode) {
    builder = std::make_unique<llvm::IRBuilder<>>(*this->mod_ctx.llvm_context);
}

// MARK: Helpers

void CodeGenerator::add_c_functions() {
    // nico_rt_printf
    if (!mod_ctx.ir_module->getFunction("nico_rt_printf")) {
        llvm::FunctionType* printf_type = llvm::FunctionType::get(
            llvm::Type::getInt32Ty(*mod_ctx.llvm_context),
            {llvm::PointerType::get(*mod_ctx.llvm_context, 0)},
            true // true = variadic
        );
        llvm::Function::Create(
            printf_type,
            llvm::Function::ExternalLinkage,
            "nico_rt_printf",
            *mod_ctx.ir_module
        );
    }
    // nico_rt_printerrf
    if (!mod_ctx.ir_module->getFunction("nico_rt_printerrf")) {
        llvm::FunctionType* printerrf_type = llvm::FunctionType::get(
            llvm::Type::getInt32Ty(*mod_ctx.llvm_context),
            {llvm::PointerType::get(*mod_ctx.llvm_context, 0)},
            true // true = variadic
        );
        llvm::Function::Create(
            printerrf_type,
            llvm::Function::ExternalLinkage,
            "nico_rt_printerrf",
            *mod_ctx.ir_module
        );
    }
    // nico_rt_abort
    if (!mod_ctx.ir_module->getFunction("nico_rt_abort")) {
        llvm::FunctionType* abort_type = llvm::FunctionType::get(
            llvm::Type::getVoidTy(*mod_ctx.llvm_context),
            {},
            false
        );
        llvm::Function::Create(
            abort_type,
            llvm::Function::ExternalLinkage,
            "nico_rt_abort",
            *mod_ctx.ir_module
        );
    }
    // nico_rt_exit
    if (!mod_ctx.ir_module->getFunction("nico_rt_exit")) {
        llvm::FunctionType* exit_type = llvm::FunctionType::get(
            llvm::Type::getVoidTy(*mod_ctx.llvm_context),
            {llvm::Type::getInt32Ty(*mod_ctx.llvm_context)},
            false
        );
        llvm::Function::Create(
            exit_type,
            llvm::Function::ExternalLinkage,
            "nico_rt_exit",
            *mod_ctx.ir_module
        );
    }
    // nico_rt_malloc
    if (!mod_ctx.ir_module->getFunction("nico_rt_malloc")) {
        llvm::FunctionType* malloc_type = llvm::FunctionType::get(
            llvm::PointerType::get(*mod_ctx.llvm_context, 0),
            {llvm::Type::getIntNTy(*mod_ctx.llvm_context, sizeof(size_t) * 8)},
            false
        );
        llvm::Function::Create(
            malloc_type,
            llvm::Function::ExternalLinkage,
            "nico_rt_malloc",
            *mod_ctx.ir_module
        );
    }
    // nico_rt_free
    if (!mod_ctx.ir_module->getFunction("nico_rt_free")) {
        llvm::FunctionType* free_type = llvm::FunctionType::get(
            llvm::Type::getVoidTy(*mod_ctx.llvm_context),
            {llvm::PointerType::get(*mod_ctx.llvm_context, 0)},
            false
        );
        llvm::Function::Create(
            free_type,
            llvm::Function::ExternalLinkage,
            "nico_rt_free",
            *mod_ctx.ir_module
        );
    }
    // nico_rt_panic
    if (!mod_ctx.ir_module->getFunction("nico_rt_panic")) {
        llvm::FunctionType* panic_type = llvm::FunctionType::get(
            llvm::Type::getVoidTy(*mod_ctx.llvm_context),
            {},
            false
        );
        llvm::Function::Create(
            panic_type,
            llvm::Function::ExternalLinkage,
            "nico_rt_panic",
            *mod_ctx.ir_module
        );
    }
}

llvm::GlobalVariable* CodeGenerator::get_global_string(std::string_view str) {
    auto [it, inserted] = global_string_map.try_emplace(std::string(str));
    if (!inserted) {
        return it->second;
    }

    it->second = builder->CreateGlobalString(str);
    return it->second;
}

void CodeGenerator::add_panic(
    std::string_view message_fmt_string,
    std::vector<llvm::Value*> message_fmt_args,
    const Location& location
) {
    auto printerrf_fn = mod_ctx.ir_module->getFunction("nico_rt_printerrf");
    if (!printerrf_fn) {
        panic("Failed to find nico_rt_printerrf function in IR module.");
    }

    // Starting string.
    llvm::Value* starting_string = get_global_string("PANIC: ");
    builder->CreateCall(printerrf_fn, {starting_string});

    // Message string.
    llvm::Value* message_string = get_global_string(message_fmt_string);
    std::vector<llvm::Value*> message_args = {message_string};
    message_args.insert(
        message_args.end(),
        message_fmt_args.begin(),
        message_fmt_args.end()
    );
    builder->CreateCall(printerrf_fn, message_args);

    // Location string.
    llvm::Value* location_string =
        get_global_string("\n  at %s:%d:%d\n  in `%s`\n");
    auto location_tuple = location.to_tuple();
    llvm::Value* file_name = get_global_string(std::get<0>(location_tuple));
    llvm::Value* line_number = llvm::ConstantInt::get(
        llvm::Type::getInt32Ty(*mod_ctx.llvm_context),
        std::get<1>(location_tuple)
    );
    llvm::Value* column_number = llvm::ConstantInt::get(
        llvm::Type::getInt32Ty(*mod_ctx.llvm_context),
        std::get<2>(location_tuple)
    );
    llvm::Value* func_name =
        get_global_string(control_stack.get_current_function_name());

    std::vector<llvm::Value*> location_string_args =
        {location_string, file_name, line_number, column_number, func_name};
    builder->CreateCall(printerrf_fn, location_string_args);

    // Panic behavior.
    if (panic_recoverable) {
        // Get the nico_rt_panicking global variable and set it to true.
        llvm::GlobalVariable* panicking_var =
            mod_ctx.ir_module->getGlobalVariable("nico_rt_panicking", true);
        if (!panicking_var) {
            panic(
                "Failed to find nico_rt_panicking global variable in IR module."
            );
        }
        builder->CreateStore(
            llvm::ConstantInt::get(
                llvm::Type::getInt8Ty(*mod_ctx.llvm_context),
                1
            ),
            panicking_var
        );

        auto exit_block =
            control_stack.get_exit_block(Expr::Block::Kind::Function);
        builder->CreateBr(exit_block);

        auto unreachable_block = llvm::BasicBlock::Create(
            *mod_ctx.llvm_context,
            "unreachable",
            builder->GetInsertBlock()->getParent()
        );
        builder->SetInsertPoint(unreachable_block);
    }
    else {
        auto abort_fn = mod_ctx.ir_module->getFunction("nico_rt_abort");
        if (!abort_fn) {
            panic("Failed to find nico_rt_abort function in IR module.");
        }
        builder->CreateCall(abort_fn);
    }
}

void CodeGenerator::add_panic(
    std::string_view message, const Location& location
) {
    add_panic(message, {}, location);
}

void CodeGenerator::add_div_zero_check(
    llvm::Value* divisor, const Location& location
) {
    llvm::BasicBlock* current_block = builder->GetInsertBlock();
    llvm::Function* current_function = current_block->getParent();

    llvm::BasicBlock* div_by_zero_block = llvm::BasicBlock::Create(
        *mod_ctx.llvm_context,
        "div_by_zero",
        current_function
    );
    llvm::BasicBlock* div_ok_block = llvm::BasicBlock::Create(
        *mod_ctx.llvm_context,
        "div_ok",
        current_function
    );

    llvm::Value* is_zero = builder->CreateICmpEQ(
        divisor,
        llvm::ConstantInt::get(divisor->getType(), 0)
    );
    builder->CreateCondBr(is_zero, div_by_zero_block, div_ok_block);

    // div_by_zero_block
    builder->SetInsertPoint(div_by_zero_block);
    add_panic("Division by zero.", location);
    builder->CreateUnreachable();

    // div_ok_block
    builder->SetInsertPoint(div_ok_block);
}

void CodeGenerator::add_array_bounds_check(
    llvm::Value* index, size_t array_size, const Location& location
) {
    llvm::BasicBlock* current_block = builder->GetInsertBlock();
    llvm::Function* current_function = current_block->getParent();

    llvm::BasicBlock* out_of_bounds_block = llvm::BasicBlock::Create(
        *mod_ctx.llvm_context,
        "array_out_of_bounds",
        current_function
    );
    llvm::BasicBlock* in_bounds_block = llvm::BasicBlock::Create(
        *mod_ctx.llvm_context,
        "array_in_bounds",
        current_function
    );

    llvm::Value* is_oob = builder->CreateICmpUGE(
        index,
        llvm::ConstantInt::get(index->getType(), array_size)
    );
    builder->CreateCondBr(is_oob, out_of_bounds_block, in_bounds_block);

    // out_of_bounds_block
    builder->SetInsertPoint(out_of_bounds_block);
    add_panic(
        "Array index out of bounds for array of size " +
            std::to_string(array_size) + ".",
        location
    );
    builder->CreateUnreachable();

    // in_bounds_block
    builder->SetInsertPoint(in_bounds_block);
}

void CodeGenerator::add_alloc_nullptr_check(
    llvm::Value* ptr, const Location& location
) {
    llvm::BasicBlock* current_block = builder->GetInsertBlock();
    llvm::Function* current_function = current_block->getParent();

    llvm::BasicBlock* null_ptr_block = llvm::BasicBlock::Create(
        *mod_ctx.llvm_context,
        "alloc_nullptr",
        current_function
    );
    llvm::BasicBlock* not_null_block = llvm::BasicBlock::Create(
        *mod_ctx.llvm_context,
        "not_alloc_nullptr",
        current_function
    );

    llvm::Value* is_null = builder->CreateICmpEQ(
        ptr,
        llvm::ConstantPointerNull::get(
            llvm::PointerType::get(*mod_ctx.llvm_context, 0)
        )
    );
    builder->CreateCondBr(is_null, null_ptr_block, not_null_block);

    // null_ptr_block
    builder->SetInsertPoint(null_ptr_block);
    add_panic("Memory allocation failed.", location);
    builder->CreateUnreachable();

    // not_null_block
    builder->SetInsertPoint(not_null_block);
}

void CodeGenerator::add_negative_alloc_size_check(
    llvm::Value* size_value, const Location& location
) {
    llvm::BasicBlock* current_block = builder->GetInsertBlock();
    llvm::Function* current_function = current_block->getParent();

    llvm::BasicBlock* negative_size_block = llvm::BasicBlock::Create(
        *mod_ctx.llvm_context,
        "alloc_negative_size",
        current_function
    );
    llvm::BasicBlock* non_negative_size_block = llvm::BasicBlock::Create(
        *mod_ctx.llvm_context,
        "alloc_non_negative_size",
        current_function
    );

    llvm::Value* is_negative = builder->CreateICmpSLT(
        size_value,
        llvm::ConstantInt::get(size_value->getType(), 0)
    );
    builder->CreateCondBr(
        is_negative,
        negative_size_block,
        non_negative_size_block
    );

    // negative_size_block
    builder->SetInsertPoint(negative_size_block);
    add_panic(
        "Allocation amount expression evaluated to a negative value.",
        location
    );
    builder->CreateUnreachable();

    // non_negative_size_block
    builder->SetInsertPoint(non_negative_size_block);
}

// MARK: Statements

std::any CodeGenerator::visit(Stmt::Expression* stmt) {
    stmt->expression->accept(this, false);
    return std::any();
}

std::any CodeGenerator::visit(Stmt::Let* stmt) {
    auto binding_entry = stmt->binding_entry.lock();
    auto llvm_type = binding_entry->binding.type->get_llvm_type(builder);
    auto symbol = binding_entry->symbol;

    llvm::Value* allocation = nullptr;

    if (binding_entry->is_global) {
        allocation = binding_entry->get_llvm_allocation(builder);
    }
    else {
        auto alloca_inst = builder->CreateAlloca(llvm_type, nullptr, symbol);

        stmt->binding_entry.lock()->llvm_ptr = alloca_inst;
        allocation = alloca_inst;
    }

    if (stmt->expression.has_value()) {
        // Here, storing a non-constant is okay.
        builder->CreateStore(
            std::any_cast<llvm::Value*>(
                stmt->expression.value()->accept(this, false)
            ),
            allocation
        );
    }
    return std::any();
}

std::any CodeGenerator::visit(Stmt::Static* stmt) {

    llvm::GlobalVariable* llvm_global = llvm::cast<llvm::GlobalVariable>(
        stmt->binding_entry.lock()->get_llvm_allocation(builder)
    );

    if (stmt->expression.has_value()) {
        auto initializer = std::any_cast<llvm::Value*>(
            stmt->expression.value()->accept(this, false)
        );
        auto const_initializer = llvm::cast<llvm::Constant>(initializer);
        // The initializer is a constant expression. The parser enforces this.
        llvm_global->setInitializer(const_initializer);
    }

    return std::any();
}

std::any CodeGenerator::visit(Stmt::Func* stmt) {
    auto script_block = builder->GetInsertBlock();

    auto binding_entry = stmt->binding_entry.lock();
    auto binding_type = binding_entry->binding.type;
    auto func_type = Type::as_a<Type::Function>(binding_type).value();

    llvm::FunctionType* llvm_func_type =
        func_type->get_llvm_function_type(builder);

    llvm::Function* function =
        mod_ctx.ir_module->getFunction(binding_entry->symbol);
    if (function == nullptr) {
        function = llvm::Function::Create(
            llvm_func_type,
            binding_entry->get_llvm_linkage(),
            binding_entry->symbol,
            mod_ctx.ir_module.get()
        );
    }

    if (stmt->body.has_value()) {
        // Create the function's blocks.
        llvm::BasicBlock* entry_block =
            llvm::BasicBlock::Create(*mod_ctx.llvm_context, "entry", function);
        llvm::BasicBlock* exit_block =
            llvm::BasicBlock::Create(*mod_ctx.llvm_context, "exit", function);

        // Start inserting into the entry block.
        builder->SetInsertPoint(entry_block);

        // Allocate space for every parameter and store the incoming values.
        for (size_t i = 0; i < stmt->parameters.size(); ++i) {
            auto& param = stmt->parameters[i];
            llvm::Argument* llvm_param = function->getArg(i);
            llvm::AllocaInst* param_alloca = builder->CreateAlloca(
                llvm_param->getType(),
                nullptr,
                param.binding_entry.lock()->symbol
            );
            builder->CreateStore(llvm_param, param_alloca);
            param.binding_entry.lock()->llvm_ptr = param_alloca;
        }
        // Allocate space for the return value.
        llvm::AllocaInst* return_alloca = builder->CreateAlloca(
            func_type->return_type->get_llvm_type(builder),
            nullptr,
            "$retval"
        );
        // Add the block to the control stack.
        control_stack.add_function_block(
            return_alloca,
            exit_block,
            stmt->identifier->lexeme
        );

        // Generate code for the function body.
        stmt->body.value()->accept(this, false);
        // The body is always a block.

        // Jump to the exit block.
        builder->CreateBr(exit_block);
        builder->SetInsertPoint(exit_block);

        if (Type::is_a<Type::Void>(func_type->return_type)) {
            // For void functions, we can just return void.
            builder->CreateRetVoid();
        }
        else {
            // Load the return value and return it.
            llvm::Value* return_value = builder->CreateLoad(
                func_type->return_type->get_llvm_type(builder),
                return_alloca
            );
            builder->CreateRet(return_value);
        }

        // Pop the function block from the control stack.
        control_stack.pop_block();
    }

    // Use a global variable to hold the function pointer.
    llvm::GlobalVariable* llvm_global = llvm::cast<llvm::GlobalVariable>(
        stmt->binding_entry.lock()->get_llvm_allocation(builder)
    );
    // `get_llvm_allocation` will create a global variable if it doesn't already
    // exist. The variable may already exist if it was referenced before the
    // function was declared.

    // This global variable's name will not conflict with the function's name,
    // because global variables that reference functions have a special suffix.

    // New variable or not, the initializer is initialially set to null.
    llvm_global->setInitializer(function);
    // We set the initializer to the function.

    builder->SetInsertPoint(script_block);

    return std::any();
}

std::any CodeGenerator::visit(Stmt::Print* stmt) {
    llvm::Function* printf_fn =
        mod_ctx.ir_module->getFunction("nico_rt_printf");
    if (!printf_fn) {
        panic("Failed to find printf function in IR module.");
    }

    llvm::Value* format_str = nullptr;
    for (const auto& expr : stmt->expressions) {
        auto value = std::any_cast<llvm::Value*>(expr->accept(this, false));
        auto [fmt, fmt_args] = expr->type->to_print_args(builder, value);
        auto args = std::vector<llvm::Value*>{get_global_string(fmt)};
        args.insert(args.end(), fmt_args.begin(), fmt_args.end());
        builder->CreateCall(printf_fn, args);
    }

    if (repl_mode) {
        // In REPL mode, add an extra newline.
        format_str = get_global_string("\n");
        builder->CreateCall(printf_fn, {format_str});
    }

    // Generate code for the print statement
    return std::any();
}

std::any CodeGenerator::visit(Stmt::Dealloc* stmt) {
    auto expr_value =
        std::any_cast<llvm::Value*>(stmt->expression->accept(this, false));
    llvm::Function* free_fn = mod_ctx.ir_module->getFunction("nico_rt_free");
    if (!free_fn) {
        panic("Failed to find free function in IR module.");
    }

    builder->CreateCall(free_fn, {expr_value});

    return std::any();
}

std::any CodeGenerator::visit(Stmt::Panic* stmt) {
    std::string full_fmt_string;
    std::vector<llvm::Value*> full_fmt_args;
    for (const auto& expr : stmt->expressions) {
        auto value = std::any_cast<llvm::Value*>(expr->accept(this, false));
        auto [fmt, fmt_args] = expr->type->to_print_args(builder, value);

        full_fmt_string += fmt;
        full_fmt_args
            .insert(full_fmt_args.end(), fmt_args.begin(), fmt_args.end());
    }
    add_panic(full_fmt_string, full_fmt_args, stmt->location);

    return std::any();
}

std::any CodeGenerator::visit(Stmt::Pass* /*stmt*/) {
    // A pass statement does nothing.
    return std::any();
}

std::any CodeGenerator::visit(Stmt::Yield* stmt) {
    // Evaluate the expression to yield.
    auto yield_value =
        std::any_cast<llvm::Value*>(stmt->expression->accept(this, false));

    // Determine if this yield statement requires an unreachable block after it.
    bool require_unreachable_block = false;

    if (stmt->yield_token->tok_type == Tok::KwYield) {
        Expr::Block::Kind target_kind = stmt->target_block.lock()->kind;
        builder->CreateStore(
            yield_value,
            control_stack.get_yield_allocation(target_kind)
        );
    }
    else if (stmt->yield_token->tok_type == Tok::KwBreak) {
        // For break statements, find the nearest enclosing loop block.
        builder->CreateStore(
            yield_value,
            control_stack.get_yield_allocation(Expr::Block::Kind::Loop)
        );
        builder->CreateBr(
            control_stack.get_exit_block(Expr::Block::Kind::Loop)
        );
        require_unreachable_block = true;
    }
    else if (stmt->yield_token->tok_type == Tok::KwReturn) {
        // For return statements, find the nearest enclosing function block.
        builder->CreateStore(
            yield_value,
            control_stack.get_yield_allocation(Expr::Block::Kind::Function)
        );
        builder->CreateBr(
            control_stack.get_exit_block(Expr::Block::Kind::Function)
        );
        require_unreachable_block = true;
    }
    else {
        panic(
            "Expected yield token; got " +
            std::string(stmt->yield_token->lexeme) + "."
        );
        return std::any();
    }

    if (require_unreachable_block) {
        // After a break or return, we need to create a new block to continue
        // generating code in.
        auto unreachable_block = llvm::BasicBlock::Create(
            *mod_ctx.llvm_context,
            "unreachable",
            builder->GetInsertBlock()->getParent()
        );
        builder->SetInsertPoint(unreachable_block);
        // We allow statements to appear after a break or return, but they will
        // unreachable. LLVM has an "unreachable" instruction, but only as a
        // block terminator.
        // In the future, we can change prevent code generation after a break or
        // return.
    }

    return std::any();
}

std::any CodeGenerator::visit(Stmt::Continue* /*stmt*/) {
    // Generate code for the continue statement
    builder->CreateBr(control_stack.get_continue_block());
    auto unreachable_block = llvm::BasicBlock::Create(
        *mod_ctx.llvm_context,
        "unreachable",
        builder->GetInsertBlock()->getParent()
    );
    builder->SetInsertPoint(unreachable_block);
    return std::any();
}

std::any CodeGenerator::visit(Stmt::Module* stmt) {
    // Module statements do not generate any code.
    return std::any();
}

std::any CodeGenerator::visit(Stmt::Namespace* stmt) {
    // Visit each statement in the namespace block.
    for (const auto& decl : stmt->stmts) {
        decl->accept(this);
    }
    return std::any();
}

std::any CodeGenerator::visit(Stmt::ExternBlock* stmt) {
    // Visit each statement in the extern block.
    for (const auto& decl : stmt->stmts) {
        decl->accept(this);
    }
    return std::any();
}

std::any CodeGenerator::visit(Stmt::TypeDef* /*stmt*/) {
    // Typedef declarations do not generate any code.
    return std::any();
}

std::any CodeGenerator::visit(Stmt::StructDef* stmt) {
    // Visit each statement in the struct definition block.
    for (const auto& decl : stmt->stmts) {
        decl->accept(this);
    }
    return std::any();
}

std::any CodeGenerator::visit(Stmt::Field* /*stmt*/) {
    // Field definitions do not generate any code.
    return std::any();
}

std::any CodeGenerator::visit(Stmt::Eof* stmt) {
    // Generate code for the end-of-file (EOF) statement
    return std::any();
}

// MARK: Expressions

std::any CodeGenerator::visit(Expr::Assign* expr, bool as_lvalue) {
    auto left_ptr = std::any_cast<llvm::Value*>(expr->left->accept(this, true));
    auto right = std::any_cast<llvm::Value*>(expr->right->accept(this, false));

    builder->CreateStore(right, left_ptr);
    return right;
}

std::any CodeGenerator::visit(Expr::Logical* expr, bool as_lvalue) {
    llvm::Value* result = nullptr;
    llvm::BasicBlock* current_block = builder->GetInsertBlock();
    llvm::Function* current_function = current_block->getParent();

    llvm::BasicBlock* then_block = llvm::BasicBlock::Create(
        *mod_ctx.llvm_context,
        "logic_then",
        current_function
    );
    llvm::BasicBlock* skip_block = llvm::BasicBlock::Create(
        *mod_ctx.llvm_context,
        "logic_skip",
        current_function
    );
    llvm::BasicBlock* merge_block = llvm::BasicBlock::Create(
        *mod_ctx.llvm_context,
        "logic_end",
        current_function
    );

    auto left = std::any_cast<llvm::Value*>(expr->left->accept(this, false));

    // This will store the value to use when skipping the right side; either
    // true or false
    llvm::Value* skip_val = nullptr;

    if (expr->op->tok_type == Tok::KwAnd) {
        skip_val = llvm::ConstantInt::getFalse(*mod_ctx.llvm_context);
        builder->CreateCondBr(left, then_block, skip_block);
    }
    else if (expr->op->tok_type == Tok::KwOr) {
        skip_val = llvm::ConstantInt::getTrue(*mod_ctx.llvm_context);
        builder->CreateCondBr(left, skip_block, then_block);
    }
    else {
        panic(
            "Expected logical operator; got " + std::string(expr->op->lexeme) +
            "."
        );
        return std::any();
    }

    // then_block: evaluate right
    builder->SetInsertPoint(then_block);
    auto right_val =
        std::any_cast<llvm::Value*>(expr->right->accept(this, false));
    llvm::BasicBlock* right_block = builder->GetInsertBlock();
    builder->CreateBr(merge_block);

    // skip_block: jumps to merge (used for phi node)
    builder->SetInsertPoint(skip_block);
    builder->CreateBr(merge_block);

    // merge_block: phi node to select the correct value
    builder->SetInsertPoint(merge_block);
    llvm::PHINode* phi =
        builder->CreatePHI(expr->type->get_llvm_type(builder), 2);
    phi->addIncoming(right_val, right_block);
    phi->addIncoming(skip_val, skip_block);
    result = phi;
    return result;
}

std::any CodeGenerator::visit(Expr::Binary* expr, bool as_lvalue) {
    llvm::Value* result = nullptr;
    auto left = std::any_cast<llvm::Value*>(expr->left->accept(this, false));
    auto right = std::any_cast<llvm::Value*>(expr->right->accept(this, false));

    switch (expr->operation) {
    case Expr::Binary::Operation::Null:
        panic(
            "Binary operation not set; this should have been filled in by the "
            "type checker."
        );
        break;
    case Expr::Binary::Operation::IntAdd:
        result = builder->CreateAdd(left, right);
        break;
    case Expr::Binary::Operation::IntSub:
        result = builder->CreateSub(left, right);
        break;
    case Expr::Binary::Operation::IntMul:
        result = builder->CreateMul(left, right);
        break;
    case Expr::Binary::Operation::SIntDiv:
        result = builder->CreateSDiv(left, right);
        break;
    case Expr::Binary::Operation::UIntDiv:
        result = builder->CreateUDiv(left, right);
        break;
    case Expr::Binary::Operation::SIntRem:
        result = builder->CreateSRem(left, right);
        break;
    case Expr::Binary::Operation::UIntRem:
        result = builder->CreateURem(left, right);
        break;
    case Expr::Binary::Operation::IntEq:
        result = builder->CreateICmpEQ(left, right);
        break;
    case Expr::Binary::Operation::IntNeq:
        result = builder->CreateICmpNE(left, right);
        break;
    case Expr::Binary::Operation::SIntLT:
        result = builder->CreateICmpSLT(left, right);
        break;
    case Expr::Binary::Operation::SIntLE:
        result = builder->CreateICmpSLE(left, right);
        break;
    case Expr::Binary::Operation::UIntLT:
        result = builder->CreateICmpULT(left, right);
        break;
    case Expr::Binary::Operation::UIntLE:
        result = builder->CreateICmpULE(left, right);
        break;
    case Expr::Binary::Operation::SIntGT:
        result = builder->CreateICmpSGT(left, right);
        break;
    case Expr::Binary::Operation::SIntGE:
        result = builder->CreateICmpSGE(left, right);
        break;
    case Expr::Binary::Operation::UIntGT:
        result = builder->CreateICmpUGT(left, right);
        break;
    case Expr::Binary::Operation::UIntGE:
        result = builder->CreateICmpUGE(left, right);
        break;
    case Expr::Binary::Operation::FPAdd:
        result = builder->CreateFAdd(left, right);
        break;
    case Expr::Binary::Operation::FPSub:
        result = builder->CreateFSub(left, right);
        break;
    case Expr::Binary::Operation::FPMul:
        result = builder->CreateFMul(left, right);
        break;
    case Expr::Binary::Operation::FPDiv:
        result = builder->CreateFDiv(left, right);
        break;
    case Expr::Binary::Operation::FPRem:
        result = builder->CreateFRem(left, right);
        break;
    case Expr::Binary::Operation::FPEq:
        result = builder->CreateFCmpUEQ(left, right);
        break;
    case Expr::Binary::Operation::FPNeq:
        result = builder->CreateFCmpUNE(left, right);
        break;
    case Expr::Binary::Operation::FPLT:
        result = builder->CreateFCmpULT(left, right);
        break;
    case Expr::Binary::Operation::FPLE:
        result = builder->CreateFCmpULE(left, right);
        break;
    case Expr::Binary::Operation::FPGT:
        result = builder->CreateFCmpUGT(left, right);
        break;
    case Expr::Binary::Operation::FPGE:
        result = builder->CreateFCmpUGE(left, right);
        break;
    default:
        panic("Unknown binary operation.");
    }

    return result;
}

std::any CodeGenerator::visit(Expr::Unary* expr, bool as_lvalue) {
    llvm::Value* result = nullptr;
    auto right = std::any_cast<llvm::Value*>(expr->right->accept(this, false));

    switch (expr->operation) {
    case Expr::Unary::Operation::Null:
        panic(
            "Unary operation not set; this should have been filled in by the "
            "type checker."
        );
        break;
    case Expr::Unary::Operation::Neg:
        result = builder->CreateNeg(right);
        break;
    case Expr::Unary::Operation::FNeg:
        result = builder->CreateFNeg(right);
        break;
    case Expr::Unary::Operation::Not:
        result = builder->CreateNot(right);
        break;
    default:
        panic("Unknown unary operation.");
    }

    return result;
}

std::any CodeGenerator::visit(Expr::Address* expr, bool as_lvalue) {
    return std::any_cast<llvm::Value*>(expr->right->accept(this, true));
}

std::any CodeGenerator::visit(Expr::Deref* expr, bool as_lvalue) {
    llvm::Value* result =
        std::any_cast<llvm::Value*>(expr->right->accept(this, false));

    if (as_lvalue) {
        return result;
    }
    else {
        result =
            builder->CreateLoad(expr->type->get_llvm_type(builder), result);
        return result;
    }
}

std::any CodeGenerator::visit(Expr::Cast* expr, bool as_lvalue) {
    llvm::Value* result = nullptr;
    auto inner_expr =
        std::any_cast<llvm::Value*>(expr->expression->accept(this, false));

    switch (expr->operation) {
    case Expr::Cast::Operation::Null:
        panic(
            "Cast operation not set; this should have been filled in by the "
            "type checker."
        );
        break;
    case Expr::Cast::Operation::NoOp:
        result = inner_expr;
        break;
    case Expr::Cast::Operation::SignExt:
        result =
            builder->CreateSExt(inner_expr, expr->type->get_llvm_type(builder));
        break;
    case Expr::Cast::Operation::ZeroExt:
        result =
            builder->CreateZExt(inner_expr, expr->type->get_llvm_type(builder));
        break;
    case Expr::Cast::Operation::FPExt:
        result = builder->CreateFPExt(
            inner_expr,
            expr->type->get_llvm_type(builder)
        );
        break;
    case Expr::Cast::Operation::IntTrunc:
        result = builder->CreateTrunc(
            inner_expr,
            expr->type->get_llvm_type(builder)
        );
        break;
    case Expr::Cast::Operation::FPTrunc:
        result = builder->CreateFPTrunc(
            inner_expr,
            expr->type->get_llvm_type(builder)
        );
        break;
    case Expr::Cast::Operation::FPToSInt: {
        // Clamp the FP value to the range of the target signed integer type
        auto int_type = Type::as_a<Type::Int>(expr->type).value();
        auto min_val = llvm::ConstantFP::get(
            inner_expr->getType(),
            (double)int_type->get_min_value()
        );
        auto max_val = llvm::ConstantFP::get(
            inner_expr->getType(),
            (double)int_type->get_max_value()
        );
        auto clamped = builder->CreateSelect(
            builder->CreateFCmpOLT(inner_expr, min_val),
            min_val,
            builder->CreateSelect(
                builder->CreateFCmpOGT(inner_expr, max_val),
                max_val,
                inner_expr
            )
        );
        result =
            builder->CreateFPToSI(clamped, expr->type->get_llvm_type(builder));
        break;
    }
    case Expr::Cast::Operation::FPToUInt: {
        // Clamp the FP value to the range of the target unsigned integer type
        auto int_type = Type::as_a<Type::Int>(expr->type).value();
        auto min_val = llvm::ConstantFP::get(
            inner_expr->getType(),
            0.0
        ); // Unsigned integers have a minimum of 0
        auto max_val = llvm::ConstantFP::get(
            inner_expr->getType(),
            (double)int_type->get_max_value()
        );
        auto clamped = builder->CreateSelect(
            builder->CreateFCmpOLT(inner_expr, min_val),
            min_val,
            builder->CreateSelect(
                builder->CreateFCmpOGT(inner_expr, max_val),
                max_val,
                inner_expr
            )
        );
        result =
            builder->CreateFPToUI(clamped, expr->type->get_llvm_type(builder));
        break;
    }
    case Expr::Cast::Operation::SIntToFP:
        result = builder->CreateSIToFP(
            inner_expr,
            expr->type->get_llvm_type(builder)
        );
        break;
    case Expr::Cast::Operation::UIntToFP:
        result = builder->CreateUIToFP(
            inner_expr,
            expr->type->get_llvm_type(builder)
        );
        break;
    case Expr::Cast::Operation::IntToBool:
        result = builder->CreateICmpNE(
            inner_expr,
            llvm::ConstantInt::get(inner_expr->getType(), 0)
        );
        break;
    case Expr::Cast::Operation::FPToBool:
        result = builder->CreateFCmpUNE(
            inner_expr,
            llvm::ConstantFP::get(inner_expr->getType(), 0.0)
        );
        break;
    case Expr::Cast::Operation::ReinterpretBits:
        result = builder->CreateBitCast(
            inner_expr,
            expr->type->get_llvm_type(builder)
        );
        break;
    default:
        panic("Unknown cast operation.");
    }

    return result;
}

std::any CodeGenerator::visit(Expr::Access* expr, bool as_lvalue) {
    llvm::Value* result = nullptr;

    auto left = std::any_cast<llvm::Value*>(expr->left->accept(this, true));
    auto struct_type =
        llvm::cast<llvm::StructType>(expr->left->type->get_llvm_type(builder));

    if (Type::is_a<Type::Tuple>(expr->left->type)) {
        llvm::Value* element_ptr = builder->CreateStructGEP(
            struct_type,
            left,
            std::any_cast<size_t>(expr->right_token->literal),
            "tuple_element"
        );

        if (as_lvalue) {
            result = element_ptr;
        }
        else {
            result = builder->CreateLoad(
                expr->type->get_llvm_type(builder),
                element_ptr
            );
        }
    }
    else if (
        auto obj_type =
            Type::as_a<Type::Object>(expr->left->type).value_or(nullptr)
    ) {
        auto field_index =
            obj_type->fields.get_index(std::string(expr->right_token->lexeme));
        if (field_index == -1) {
            panic(
                "Field `" + std::string(expr->right_token->lexeme) +
                "` not found in type `" + obj_type->to_string() + "`."
            );
        }

        llvm::Value* field_ptr = builder->CreateStructGEP(
            struct_type,
            left,
            field_index,
            "object_field"
        );

        if (as_lvalue) {
            result = field_ptr;
        }
        else {
            result = builder->CreateLoad(
                expr->type->get_llvm_type(builder),
                field_ptr
            );
        }
    }
    else if (
        auto struct_type =
            Type::as_a<Type::Struct>(expr->left->type).value_or(nullptr)
    ) {
        auto field_index = struct_type->fields.get_index(
            std::string(expr->right_token->lexeme)
        );
        if (field_index == -1) {
            panic(
                "Field `" + std::string(expr->right_token->lexeme) +
                "` not found in type `" + struct_type->to_string() + "`."
            );
        }

        llvm::Value* field_ptr = builder->CreateStructGEP(
            struct_type->get_llvm_type(builder),
            left,
            field_index,
            "struct_field"
        );

        if (as_lvalue) {
            result = field_ptr;
        }
        else {
            result = builder->CreateLoad(
                expr->type->get_llvm_type(builder),
                field_ptr
            );
        }
    }
    else {
        panic(
            "Unexpected type for access expression: `" +
            expr->left->type->to_string() + "`."
        );
    }
    return result;
}

std::any CodeGenerator::visit(Expr::Subscript* expr, bool as_lvalue) {
    // Get the array pointer
    auto array_ptr =
        std::any_cast<llvm::Value*>(expr->left->accept(this, true));
    // Get the index
    auto index = std::any_cast<llvm::Value*>(expr->index->accept(this, false));

    // Handle array types
    if (auto array_type =
            Type::as_a<Type::Array>(expr->left->type).value_or(nullptr)) {

        if (array_type->size.has_value()) {
            add_array_bounds_check(
                index,
                array_type->size.value(),
                expr->index->location
            );
        }

        // Get the element pointer
        llvm::Value* element_ptr = builder->CreateGEP(
            array_type->base->get_llvm_type(builder),
            array_ptr,
            index,
            "array_element"
        );
        if (as_lvalue) {
            return element_ptr;
        }
        else {
            llvm::Value* result = builder->CreateLoad(
                expr->type->get_llvm_type(builder),
                element_ptr
            );
            return result;
        }
    }

    panic("Left expression is not an array type.");
    return std::any();
}

std::any CodeGenerator::visit(Expr::Call* expr, bool as_lvalue) {
    // Visit the callee.
    auto callee =
        std::any_cast<llvm::Value*>(expr->callee->accept(this, false));
    auto callee_fn_type =
        Type::as_a<Type::Function>(expr->callee->type).value();
    if (!callee_fn_type) {
        panic(
            "Callee is not a function type. Found: " +
            expr->callee->type->to_string()
        );
    }
    // callee is a global variable containing a function pointer.

    // Visit each argument.
    std::vector<llvm::Value*> args;
    for (const auto& [_, arg_weak_ptr] : expr->actual_args) {
        args.push_back(
            std::any_cast<llvm::Value*>(
                arg_weak_ptr.lock()->accept(this, false)
            )
        );
    }

    // Make the call.
    llvm::Value* result = builder->CreateCall(
        callee_fn_type->get_llvm_function_type(builder),
        callee,
        args
    );

    if (Type::is_a<Type::Void>(callee_fn_type->return_type)) {
        // If the function returns void, we spawn an empty struct.
        result = llvm::Constant::getNullValue(
            callee_fn_type->return_type->get_llvm_type(builder)
        );
    }

    if (panic_recoverable) {
        // Create a "proceed" block
        llvm::BasicBlock* proceed_block = llvm::BasicBlock::Create(
            *mod_ctx.llvm_context,
            "proceed",
            builder->GetInsertBlock()->getParent()
        );
        // Conditionally branch to exit block if `nico_rt_panicking` is true.
        llvm::Value* panicking_var =
            mod_ctx.ir_module->getGlobalVariable("nico_rt_panicking", true);
        if (!panicking_var) {
            panic(
                "Failed to find `nico_rt_panicking` global variable in IR "
                "module."
            );
        }
        llvm::Value* is_panicking = builder->CreateLoad(
            llvm::Type::getInt1Ty(*mod_ctx.llvm_context),
            panicking_var
        );
        builder->CreateCondBr(
            is_panicking,
            control_stack.get_exit_block(Expr::Block::Kind::Function),
            proceed_block
        );
        // Set the insertion point to the proceed block.
        builder->SetInsertPoint(proceed_block);
    }

    return result;
}

std::any CodeGenerator::visit(Expr::SizeOf* expr, bool as_lvalue) {
    llvm::Value* result = nullptr;
    size_t type_size = expr->inner_type->get_llvm_type_size(builder);

    result = llvm::ConstantInt::get(
        llvm::Type::getInt64Ty(*mod_ctx.llvm_context),
        type_size
    );

    return result;
}

std::any CodeGenerator::visit(Expr::Alloc* expr, bool as_lvalue) {
    llvm::Value* result = nullptr;
    llvm::Value* alloc_size = nullptr;

    auto pointer_type = Type::as_a<Type::RawTypedPtr>(expr->type).value();

    if (expr->amount_expr.has_value()) {
        // `alloc for`
        size_t type_size = Type::as_a<Type::Array>(pointer_type->base)
                               .value()
                               ->base->get_llvm_type_size(builder);

        llvm::Value* type_size_value = llvm::ConstantInt::get(
            llvm::Type::getInt64Ty(*mod_ctx.llvm_context),
            type_size
        );
        auto amount_value = std::any_cast<llvm::Value*>(
            expr->amount_expr.value()->accept(this, false)
        );
        // amount_value is definitely an integer, but may not be a u64.
        // Use SExt to convert it.
        if (amount_value->getType()->isIntegerTy(64) == false) {
            amount_value = builder->CreateSExt(
                amount_value,
                llvm::Type::getInt64Ty(*mod_ctx.llvm_context),
                "alloc_amount_u64"
            );
        }
        add_negative_alloc_size_check(amount_value, expr->location);

        alloc_size = builder->CreateMul(
            type_size_value,
            amount_value,
            "total_alloc_size"
        );
    }
    else {
        // `alloc`
        size_t type_size = pointer_type->base->get_llvm_type_size(builder);
        alloc_size = llvm::ConstantInt::get(
            llvm::Type::getInt64Ty(*mod_ctx.llvm_context),
            type_size
        );
    }

    llvm::Function* malloc_fn =
        mod_ctx.ir_module->getFunction("nico_rt_malloc");
    if (!malloc_fn) {
        panic("Failed to find malloc function in IR module.");
    }
    result = builder->CreateCall(malloc_fn, {alloc_size}, "alloc_ptr");
    add_alloc_nullptr_check(result, expr->location);

    if (expr->expression.has_value()) {
        auto expr_value = std::any_cast<llvm::Value*>(
            expr->expression.value()->accept(this, false)
        );
        builder->CreateStore(expr_value, result);
    }

    return result;
}

std::any CodeGenerator::visit(Expr::NewInst* expr, bool as_lvalue) {
    llvm::Value* result = nullptr;

    auto struct_type = Type::as_a<Type::Struct>(expr->type).value();
    auto llvm_struct_type =
        llvm::cast<llvm::StructType>(expr->type->get_llvm_type(builder));

    if (expr->is_constant()) {
        std::vector<llvm::Constant*> field_constants;
        for (auto& [name, expression] : expr->actual_args) {
            auto value = std::any_cast<llvm::Value*>(
                expression.lock()->accept(this, false)
            );
            field_constants.push_back(llvm::cast<llvm::Constant>(value));
        }
        result = llvm::ConstantStruct::get(llvm_struct_type, field_constants);
    }
    else {
        // Allocate the struct on the stack.
        auto struct_alloc =
            builder->CreateAlloca(llvm_struct_type, nullptr, "newinst");

        // Store fields in declaration order.
        size_t field_index = 0;
        for (const auto& [field_name, field_binding] : struct_type->fields) {
            auto field_ptr = builder->CreateStructGEP(
                llvm_struct_type,
                struct_alloc,
                field_index,
                "field"
            );

            auto field_value = std::any_cast<llvm::Value*>(
                expr->actual_args.at(field_name)->lock()->accept(this, false)
            );

            builder->CreateStore(field_value, field_ptr);
            ++field_index;
        }

        // The expression produces the struct value itself.
        result = builder->CreateLoad(llvm_struct_type, struct_alloc);
    }

    return result;
}

std::any CodeGenerator::visit(Expr::NameRef* expr, bool as_lvalue) {
    llvm::Value* result = nullptr;
    llvm::Value* ptr = expr->binding_entry.lock()->get_llvm_allocation(builder);

    if (as_lvalue) {
        // We use the pointer to the variable (its alloca inst or global ptr)
        result = ptr;
    }
    else {
        // We load the value from the variable's memory location
        result = builder->CreateLoad(expr->type->get_llvm_type(builder), ptr);
    }

    return result;
}

std::any CodeGenerator::visit(Expr::Literal* expr, bool as_lvalue) {
    llvm::Value* result = nullptr;

    switch (expr->token->tok_type) {
    case Tok::Int8:
        result = llvm::ConstantInt::get(
            llvm::Type::getInt8Ty(*mod_ctx.llvm_context),
            std::any_cast<int8_t>(expr->token->literal)
        );
        break;
    case Tok::Int16:
        result = llvm::ConstantInt::get(
            llvm::Type::getInt16Ty(*mod_ctx.llvm_context),
            std::any_cast<int16_t>(expr->token->literal)
        );
        break;
    case Tok::Int32:
        result = llvm::ConstantInt::get(
            llvm::Type::getInt32Ty(*mod_ctx.llvm_context),
            std::any_cast<int32_t>(expr->token->literal)
        );
        break;
    case Tok::Int64:
        result = llvm::ConstantInt::get(
            llvm::Type::getInt64Ty(*mod_ctx.llvm_context),
            std::any_cast<int64_t>(expr->token->literal)
        );
        break;
    case Tok::UInt8:
        result = llvm::ConstantInt::get(
            llvm::Type::getInt8Ty(*mod_ctx.llvm_context),
            std::any_cast<uint8_t>(expr->token->literal)
        );
        break;
    case Tok::UInt16:
        result = llvm::ConstantInt::get(
            llvm::Type::getInt16Ty(*mod_ctx.llvm_context),
            std::any_cast<uint16_t>(expr->token->literal)
        );
        break;
    case Tok::UInt32:
        result = llvm::ConstantInt::get(
            llvm::Type::getInt32Ty(*mod_ctx.llvm_context),
            std::any_cast<uint32_t>(expr->token->literal)
        );
        break;
    case Tok::UInt64:
        result = llvm::ConstantInt::get(
            llvm::Type::getInt64Ty(*mod_ctx.llvm_context),
            std::any_cast<uint64_t>(expr->token->literal)
        );
        break;
    case Tok::Float32:
        if (expr->token->lexeme == "inf32") {
            result = llvm::ConstantFP::getInfinity(
                llvm::Type::getFloatTy(*mod_ctx.llvm_context)
            );
        }
        else if (expr->token->lexeme == "nan32") {
            result = llvm::ConstantFP::getNaN(
                llvm::Type::getFloatTy(*mod_ctx.llvm_context)
            );
        }
        else {
            result = llvm::ConstantFP::get(
                llvm::Type::getFloatTy(*mod_ctx.llvm_context),
                std::any_cast<float>(expr->token->literal)
            );
        }
        break;
    case Tok::Float64:
        if (expr->token->lexeme == "inf" || expr->token->lexeme == "inf64") {
            result = llvm::ConstantFP::getInfinity(
                llvm::Type::getDoubleTy(*mod_ctx.llvm_context)
            );
        }
        else if (
            expr->token->lexeme == "nan" || expr->token->lexeme == "nan64"
        ) {
            result = llvm::ConstantFP::getNaN(
                llvm::Type::getDoubleTy(*mod_ctx.llvm_context)
            );
        }
        else {
            result = llvm::ConstantFP::get(
                llvm::Type::getDoubleTy(*mod_ctx.llvm_context),
                std::any_cast<double>(expr->token->literal)
            );
        }
        break;
    case Tok::Bool:
        result = llvm::ConstantInt::get(
            llvm::Type::getInt1Ty(*mod_ctx.llvm_context),
            expr->token->lexeme == "true"
        );
        break;
    case Tok::Str:
        result =
            get_global_string(std::any_cast<std::string>(expr->token->literal));
        break;
    case Tok::Void:
        result =
            llvm::Constant::getNullValue(expr->type->get_llvm_type(builder));
        break;
    case Tok::Nullptr:
        result = llvm::ConstantPointerNull::get(
            llvm::PointerType::get(*mod_ctx.llvm_context, 0)
        );
        break;
    default:
        panic(
            "Expected literal token; got " + std::string(expr->token->lexeme) +
            "."
        );
    }

    // Generate code for the literal expression
    return result;
}

std::any CodeGenerator::visit(Expr::Tuple* expr, bool as_lvalue) {
    llvm::Value* result = nullptr;
    llvm::StructType* tuple_type =
        llvm::cast<llvm::StructType>(expr->type->get_llvm_type(builder));

    if (expr->is_constant()) {
        std::vector<llvm::Constant*> element_constants;
        for (const auto& element : expr->elements) {
            auto value =
                std::any_cast<llvm::Value*>(element->accept(this, false));
            element_constants.push_back(llvm::cast<llvm::Constant>(value));
        }
        result = llvm::ConstantStruct::get(tuple_type, element_constants);
    }
    else {
        std::vector<llvm::Value*> element_values;
        for (const auto& element : expr->elements) {
            element_values.push_back(
                std::any_cast<llvm::Value*>(element->accept(this, false))
            );
        }
        llvm::Value* tuple_alloc =
            builder->CreateAlloca(tuple_type, nullptr, "tuple");

        for (size_t i = 0; i < element_values.size(); ++i) {
            llvm::Value* element_ptr =
                builder->CreateStructGEP(tuple_type, tuple_alloc, i, "element");
            builder->CreateStore(element_values[i], element_ptr);
        }

        result = builder->CreateLoad(tuple_type, tuple_alloc);
    }

    return result;
}

std::any CodeGenerator::visit(Expr::Array* expr, bool as_lvalue) {
    llvm::Value* result = nullptr;
    llvm::ArrayType* array_type =
        llvm::cast<llvm::ArrayType>(expr->type->get_llvm_type(builder));

    if (expr->is_constant()) {
        std::vector<llvm::Constant*> element_constants;
        for (const auto& element : expr->elements) {
            auto value =
                std::any_cast<llvm::Value*>(element->accept(this, false));
            element_constants.push_back(llvm::cast<llvm::Constant>(value));
        }
        result = llvm::ConstantArray::get(array_type, element_constants);
    }
    else {

        std::vector<llvm::Value*> element_values;
        for (const auto& element : expr->elements) {
            element_values.push_back(
                std::any_cast<llvm::Value*>(element->accept(this, false))
            );
        }
        llvm::Value* array_alloc =
            builder->CreateAlloca(array_type, nullptr, "array");

        for (size_t i = 0; i < element_values.size(); ++i) {
            llvm::Value* element_ptr = builder->CreateGEP(
                array_type,
                array_alloc,
                {llvm::ConstantInt::get(
                     llvm::Type::getInt64Ty(*mod_ctx.llvm_context),
                     0
                 ),
                 llvm::ConstantInt::get(
                     llvm::Type::getInt64Ty(*mod_ctx.llvm_context),
                     i
                 )},
                "element"
            );
            builder->CreateStore(element_values[i], element_ptr);
        }
        result = builder->CreateLoad(array_type, array_alloc);
    }

    return result;
}

std::any CodeGenerator::visit(Expr::Object* expr, bool as_lvalue) {
    llvm::Value* result = nullptr;
    llvm::StructType* struct_type =
        llvm::cast<llvm::StructType>(expr->type->get_llvm_type(builder));

    if (expr->is_constant()) {
        std::vector<llvm::Constant*> field_constants;
        for (auto& field : expr->fields) {
            auto value = std::any_cast<llvm::Value*>(
                field.expression->accept(this, false)
            );
            field_constants.push_back(llvm::cast<llvm::Constant>(value));
        }
        result = llvm::ConstantStruct::get(struct_type, field_constants);
    }
    else {
        std::vector<llvm::Value*> field_values;
        for (auto& field : expr->fields) {
            field_values.push_back(
                std::any_cast<llvm::Value*>(
                    field.expression->accept(this, false)
                )
            );
        }
        llvm::Value* struct_alloc =
            builder->CreateAlloca(struct_type, nullptr, "struct");

        for (size_t i = 0; i < field_values.size(); ++i) {
            llvm::Value* field_ptr =
                builder->CreateStructGEP(struct_type, struct_alloc, i, "field");
            builder->CreateStore(field_values[i], field_ptr);
        }

        result = builder->CreateLoad(struct_type, struct_alloc);
    }

    return result;
}

std::any CodeGenerator::visit(Expr::Block* expr, bool as_lvalue) {
    // Blocks get their own yield allocation.
    llvm::AllocaInst* yield_allocation = builder->CreateAlloca(
        expr->type->get_llvm_type(builder),
        nullptr,
        "$yieldval"
    );
    // If this is a loop or function block, this yield value may go unused, but
    // that's okay.
    control_stack.add_block(yield_allocation);

    for (auto& stmt : expr->statements) {
        stmt->accept(this);
    }

    llvm::Value* yield_value = builder->CreateLoad(
        expr->type->get_llvm_type(builder),
        yield_allocation
    );

    control_stack.pop_block();

    return yield_value;
}

std::any CodeGenerator::visit(Expr::Conditional* expr, bool as_lvalue) {
    llvm::Function* current_function = builder->GetInsertBlock()->getParent();

    llvm::BasicBlock* then_block = llvm::BasicBlock::Create(
        *mod_ctx.llvm_context,
        "cond_then",
        current_function
    );
    llvm::BasicBlock* else_block = llvm::BasicBlock::Create(
        *mod_ctx.llvm_context,
        "cond_else",
        current_function
    );
    llvm::BasicBlock* merge_block = llvm::BasicBlock::Create(
        *mod_ctx.llvm_context,
        "cond_end",
        current_function
    );

    auto condition =
        std::any_cast<llvm::Value*>(expr->condition->accept(this, false));
    builder->CreateCondBr(condition, then_block, else_block);

    // Then block
    builder->SetInsertPoint(then_block);
    auto then_value =
        std::any_cast<llvm::Value*>(expr->then_branch->accept(this, false));
    then_block = builder->GetInsertBlock();
    builder->CreateBr(merge_block);

    // Else block
    builder->SetInsertPoint(else_block);
    auto else_value =
        std::any_cast<llvm::Value*>(expr->else_branch->accept(this, false));
    else_block = builder->GetInsertBlock();
    builder->CreateBr(merge_block);

    // We reassign then_block and else_block to the current block after
    // generating their branch code. This is in case their blocks added
    // additional llvm::BasicBlocks. And we reuse the variables the save on
    // space.

    // Merge block
    builder->SetInsertPoint(merge_block);
    auto phi =
        builder->CreatePHI(expr->type->get_llvm_type(builder), 2, "cond_val");
    phi->addIncoming(then_value, then_block);
    phi->addIncoming(else_value, else_block);
    llvm::Value* yield_value = phi;

    // We *could* use a $yieldval allocation like we do with loops and
    // functions, but control flow for conditionals is more linear and easier to
    // manage with a phi node.

    return yield_value;
}

std::any CodeGenerator::visit(Expr::Loop* expr, bool as_lvalue) {
    llvm::AllocaInst* yield_allocation = builder->CreateAlloca(
        expr->type->get_llvm_type(builder),
        nullptr,
        "$breakval"
    );

    // Loops are complicated because they allow break statements, which
    // interrupt the control flow in a block. This potentially causes the yield
    // value of a plain block to become unreachable. So rather than trying to
    // salvage the yield value of the inner expression, we create a new yield
    // allocation for the loop itself. Break statements will have the ability to
    // set this yield allocation.

    llvm::Function* current_function = builder->GetInsertBlock()->getParent();

    llvm::BasicBlock* do_block = llvm::BasicBlock::Create(
        *mod_ctx.llvm_context,
        "loop_start",
        current_function
    );
    llvm::BasicBlock* merge_block = llvm::BasicBlock::Create(
        *mod_ctx.llvm_context,
        "loop_end",
        current_function
    );

    if (expr->condition.has_value()) {
        // Conditional loops, as the name implies, have a condition block.
        llvm::BasicBlock* condition_block = llvm::BasicBlock::Create(
            *mod_ctx.llvm_context,
            "loop_cond",
            current_function
        );
        control_stack
            .add_loop_block(yield_allocation, merge_block, condition_block);

        // Conditional loops include while loops and do-while loops.
        // The flow is the same: cond->do->cond->do...
        if (expr->loops_once) {
            // For do-while loops, we enter the do block first, skipping the
            // first conditional check.
            builder->CreateBr(do_block);
        }
        else {
            // For while loops, we check the condition first.
            builder->CreateBr(condition_block);
        }

        // Setup the condition block.
        builder->SetInsertPoint(condition_block);
        auto condition = std::any_cast<llvm::Value*>(
            expr->condition.value()->accept(this, false)
        );
        builder->CreateCondBr(condition, do_block, merge_block);

        builder->SetInsertPoint(do_block);
        // For conditional loops, we ignore the value of the loop body because
        // the yield value is always `()`, which is already the default value
        // for the yield allocation.
        expr->body->accept(this, false);
        builder->CreateBr(condition_block);
    }
    else {
        control_stack.add_loop_block(yield_allocation, merge_block, do_block);

        // Non-conditional loops have no condition block.
        // The flow is simply: do->do->do...
        // The only way to exit the loop is with a break statement, which is
        // accessible through the block list.
        builder->CreateBr(do_block);
        builder->SetInsertPoint(do_block);
        expr->body->accept(this, false);
        // For non-conditional loops, we also ignore the value of
        // the loop body because the yield value is set by break statements,
        // which are the only way to exit the loop.
        builder->CreateBr(do_block);
    }

    builder->SetInsertPoint(merge_block);
    llvm::Value* yield_value = builder->CreateLoad(
        expr->type->get_llvm_type(builder),
        control_stack.get_yield_allocation(Expr::Block::Kind::Loop)
    );

    control_stack.pop_block();

    return yield_value;
}

bool CodeGenerator::verify_ir() {
    if (ir_printing_enabled) {
        mod_ctx.ir_module->print(llvm::outs(), nullptr);
    }

    std::string error_str;
    llvm::raw_string_ostream error_stream(error_str);

    bool failed = llvm::verifyModule(*mod_ctx.ir_module, &error_stream);
    if (failed) {
        error_stream.flush(); // Ensure all output is written to error_str
        panic(std::string("IR verification failed: ") + error_str);
    }
    return !failed;
}

void CodeGenerator::generate_preamble(
    const std::shared_ptr<FrontendContext>& context
) {
    // Add the nico runtime functions to the module.
    add_c_functions();

    // Add panicking global variable only if it doesn't already exist anywhere.
    auto panicking_var =
        mod_ctx.ir_module->getGlobalVariable("nico_rt_panicking", true);
    if (!panicking_var) {
        panicking_var = new llvm::GlobalVariable(
            *mod_ctx.ir_module,
            llvm::Type::getInt8Ty(builder->getContext()),
            false, // isConstant
            llvm::GlobalValue::ExternalLinkage,
            nullptr, // No initializer; it is defined in nico_rt
            "nico_rt_panicking"
        );
    }
}

void CodeGenerator::generate_script_func(
    const std::shared_ptr<FrontendContext>& context,
    std::string_view script_fn_name
) {
    llvm::FunctionType* script_fn_type =
        llvm::FunctionType::get(builder->getInt32Ty(), false);
    llvm::Function* script_fn = llvm::Function::Create(
        script_fn_type,
        llvm::Function::ExternalLinkage,
        script_fn_name,
        mod_ctx.ir_module.get()
    );

    // Create a basic block for the script function
    llvm::BasicBlock* entry_block =
        llvm::BasicBlock::Create(*mod_ctx.llvm_context, "entry", script_fn);
    llvm::BasicBlock* exit_block =
        llvm::BasicBlock::Create(*mod_ctx.llvm_context, "exit", script_fn);

    // Start inserting instructions into the entry block.
    builder->SetInsertPoint(entry_block);

    // Allocate space for the return value.
    llvm::AllocaInst* ret_val =
        builder->CreateAlloca(builder->getInt32Ty(), nullptr, "$retval");

    // Append the exit block to the block list.
    control_stack.add_script_block(ret_val, exit_block);

    // CODE STARTS HERE

    for (size_t i = context->stmts_processed; i < context->stmts.size(); ++i) {
        context->stmts[i]->accept(this);
    }

    // CODE ENDS HERE

    // Jump to exit block
    builder->CreateBr(exit_block);
    builder->SetInsertPoint(exit_block);

    control_stack.pop_block();

    // Assign to ret_val
    if (panic_recoverable) {
        // If we're in a panic-recoverable mode, we need to check if we're
        // panicking before returning. If we are, we return the panic exit code
        // instead of the normal return value.
        auto panicking_var =
            mod_ctx.ir_module->getGlobalVariable("nico_rt_panicking", true);
        if (!panicking_var) {
            panic(
                "Failed to find `nico_rt_panicking` global variable in IR "
                "module. "
                "Was preamble generated?"
            );
        }

        llvm::Value* is_panicking = builder->CreateLoad(
            llvm::Type::getInt1Ty(*mod_ctx.llvm_context),
            panicking_var
        );
        llvm::Value* ret_value = builder->CreateSelect(
            is_panicking,
            llvm::ConstantInt::get(
                llvm::Type::getInt32Ty(*mod_ctx.llvm_context),
                nico::config::nico_panic_exit_code
            ),
            builder->getInt32(0)
        );
        builder->CreateStore(ret_value, ret_val);
    }
    else {
        builder->CreateStore(builder->getInt32(0), ret_val);
    }

    // Return the value from ret_val
    builder->CreateRet(builder->CreateLoad(builder->getInt32Ty(), ret_val));
}

void CodeGenerator::generate_main_func(
    std::string_view script_fn_name, std::string_view main_fn_name
) {
    // Generate the main function that calls $script
    llvm::FunctionType* main_fn_type = llvm::FunctionType::get(
        builder->getInt32Ty(),
        {builder->getInt32Ty(), builder->getPtrTy()},
        false
    );

    llvm::Function* main_fn = llvm::Function::Create(
        main_fn_type,
        llvm::Function::ExternalLinkage,
        main_fn_name,
        mod_ctx.ir_module.get()
    );

    // Create a basic block for the main function
    llvm::BasicBlock* main_entry =
        llvm::BasicBlock::Create(*mod_ctx.llvm_context, "entry", main_fn);
    builder->SetInsertPoint(main_entry);

    // Call the script function
    llvm::Function* script_fn = mod_ctx.ir_module->getFunction(script_fn_name);
    llvm::Value* script_ret = builder->CreateCall(script_fn);

    // We discard the args for now; later we can come up with a way to make
    // them accessible to the user.

    // Return the result
    builder->CreateRet(script_ret);
}

void CodeGenerator::generate_exe_ir(
    std::shared_ptr<FrontendContext>& context,
    bool ir_printing_enabled,
    bool panic_recoverable,
    bool require_verification
) {
    if (IS_VARIANT(context->status, Status::Error)) {
        panic("Context is in an error state.");
    }

    CodeGenerator codegen(
        std::move(context->mod_ctx), // We temporarily take the mod_ctx object
        ir_printing_enabled,
        panic_recoverable,
        false // repl_mode
    );

    codegen.generate_preamble(context);
    codegen.generate_script_func(context, context->script_fn_name);
    codegen.generate_main_func(context->script_fn_name, context->main_fn_name);
    if (require_verification && !codegen.verify_ir()) {
        panic("IR verification failed.");
    }

    context->mod_ctx = std::move(
        codegen.mod_ctx
    ); // We give back the mod_ctx object with the generated IR.
}

void CodeGenerator::generate_repl_ir(
    std::shared_ptr<FrontendContext>& context,
    bool ir_printing_enabled,
    bool require_verification
) {
    if (IS_VARIANT(context->status, Status::Error)) {
        panic("Context is in an error state.");
    }

    auto repl_counter_str = std::to_string(++repl_counter);
    auto script_fn_name = "$script_" + repl_counter_str;
    auto main_fn_name = "$main_" + repl_counter_str;

    CodeGenerator codegen(
        std::move(context->mod_ctx),
        ir_printing_enabled,
        true, // panic_recoverable
        true  // repl_mode
    );

    codegen.generate_preamble(context);
    codegen.generate_script_func(context, script_fn_name);
    codegen.generate_main_func(script_fn_name, main_fn_name);
    if (require_verification && !codegen.verify_ir()) {
        panic("IR verification failed.");
    }

    context->mod_ctx = std::move(codegen.mod_ctx);
    context->main_fn_name = main_fn_name;
}

} // namespace nico
