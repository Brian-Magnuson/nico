#ifndef NICO_TESTS_AST_PRINTER_H
#define NICO_TESTS_AST_PRINTER_H

#include <any>
#include <memory>
#include <string>
#include <vector>

#include "nico_core/frontend/utils/ast_node.h"

namespace nico {

/**
 * @brief A class for printing the AST for debugging purposes.
 *
 * All visit functions should return an std::string representing the AST node.
 * This class does not need to be reset after use as it does not store any
 * state.
 */
class AstPrinter : public Stmt::Visitor, public Expr::Visitor {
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

public:
    /**
     * @brief Converts a single statement to a string.
     *
     * Used for debugging purposes.
     *
     * @param stmt The statement to convert.
     * @return A string representing the statement.
     */
    std::string stmt_to_string(std::shared_ptr<Stmt> stmt);

    /**
     * @brief Converts a list of statements to a list of strings.
     *
     * Used for debugging purposes.
     *
     * @param ast The AST to convert.
     * @return A list of strings representing the statements.
     */
    std::vector<std::string>
    stmts_to_strings(const std::vector<std::shared_ptr<Stmt>>& ast);
};

} // namespace nico

#endif // NICO_TESTS_AST_PRINTER_H
