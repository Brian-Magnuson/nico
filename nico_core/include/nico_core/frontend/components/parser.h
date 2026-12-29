#ifndef NICO_CORE_PARSER_H
#define NICO_CORE_PARSER_H

#include <any>
#include <charconv>
#include <concepts>
#include <memory>
#include <optional>
#include <system_error>
#include <utility>
#include <vector>

#include "nico_core/frontend/utils/ast_node.h"
#include "nico_core/frontend/utils/frontend_context.h"
#include "nico_core/frontend/utils/nodes.h"
#include "nico_core/shared/token.h"

namespace nico {

/**
 * @brief A parser to parse a vector of tokens into an abstract syntax tree.
 */
class Parser {
    // The vector of tokens to parse.
    const std::vector<std::shared_ptr<Token>> tokens;
    // Whether the parser is running in REPL mode.
    const bool repl_mode;

    // The current token index.
    unsigned current = 0;
    // Whether or not there is an incomplete statement in REPL mode.
    bool incomplete_statement = false;

    Parser(
        const std::vector<std::shared_ptr<Token>>&& tokens,
        bool repl_mode = false
    )
        : tokens(std::move(tokens)), repl_mode(repl_mode) {}

    /**
     * @brief Checks if the parser has reached the end of the tokens list.
     *
     * The end of the tokens list is reached when `current >= tokens.size()`.
     *
     * @return True if the parser has reached the end of the tokens list. False
     * otherwise.
     */
    bool is_at_end() const;

    /**
     * @brief Peeks at the current token.
     *
     * @return A pointer to the current token. If the parser has reached the end
     * of the tokens list, the last token will be returned instead.
     */
    const std::shared_ptr<Token>& peek() const;

    /**
     * @brief Peeks at the previous token.
     *
     * @return A pointer to the previous token.
     * @warning If there is no previous token, the program will abort.
     */
    const std::shared_ptr<Token>& previous() const;

    /**
     * @brief Advances the parser to the next token, returning the token that
     * was consumed.
     *
     * E.g. if the current token is a `let` token, calling advance() will
     * advance the parser to the next token and return the `let` token.
     *
     * @return A pointer to the token that was consumed. If the parser has
     * reached the end of the tokens list, the last token will be returned
     * instead.
     */
    const std::shared_ptr<Token>& advance();

    /**
     * @brief Checks if the current token's type matches any of the provided
     * types, and advances the parser if it does.
     *
     * @param types The types to match.
     * @return True if the current token's type matches any of the provided
     * types. False otherwise.
     */
    bool match(const std::vector<Tok>& types);

    /**
     * @brief Recover from errors that occur while parsing elements in list-like
     * constructs.
     *
     * List-like constructs include function parameter lists, argument lists,
     * arrays, tuples, objects, certain annotations, and modifier lists.
     *
     * This function is designed to stop at the next comma or the closing token
     * for the construct, which may allow the parser to continue parsing the
     * remaining elements in the construct and report more errors if they are
     * present.
     *
     */
    void synchronize_elements();

    /**
     * @brief Recover from errors that occur while parsing statements in
     * statement group constructs.
     *
     * Statement group constructs are any construct that contains a sequence of
     * statements, such as blocks, functions, struct definitions, etc.
     *
     * This function is designed to stop at the next safe token or the closing
     * token for the construct, which may allow the parser to continue parsing
     * the remaining statements in the construct and report more errors if they
     * are present.
     *
     */
    void synchronize_statements();

    /**
     * @brief Helper function to create a binary operator token from a compound
     * assignment operator token.
     *
     * E.g., If you want to convert `a += b` into `a = a + b`, this function
     * helps create the `+` token from the `+=` token.
     *
     * @param compound_op The compound assignment operator token.
     * @return A shared pointer to the binary operator token.
     *
     * @warning If the provided token is not a compound assignment operator,
     * the program will panic.
     */
    std::shared_ptr<Token>
    binary_op_from_compound_op(const std::shared_ptr<Token>& compound_op);

    /**
     * @brief Parses an integer from a string view.
     *
     * This function serves as a wrapper around std::from_chars to simplify
     * integer parsing.
     *
     * If the whole string is not consumed during parsing or the string does not
     * match the expected format, the error code will be set to
     * std::errc::invalid_argument.
     *
     * If the string is in the expected format, but the integer cannot be
     * represented by the target type (e.g., overflow), the error code will be
     * set to std::errc::result_out_of_range.
     *
     * @tparam T The type of the integer to parse.
     * @param str The string view containing the integer.
     * @param base The numerical base to use for parsing. Default is 10.
     * @return A pair containing the parsed number and an error code.
     */
    template <std::integral T>
    std::pair<std::any, std::errc>
    parse_number(std::string_view str, int base) {
        T value = T();
        auto [ptr, ec] =
            std::from_chars(str.data(), str.data() + str.size(), value, base);
        if (ec == std::errc() && ptr != str.data() + str.size()) {
            // Not all characters were consumed
            ec = std::errc::invalid_argument;
        }
        return {value, ec};
    }

    /**
     * @brief Parses a floating-point number from a string view.
     *
     * This function serves as a wrapper around std::from_chars to simplify
     * floating-point number parsing.
     *
     * If the whole string is not consumed during parsing or the string does not
     * match the expected format, the error code will be set to
     * std::errc::invalid_argument.
     *
     * @tparam T The type of the floating-point number to parse.
     * @param str The string view containing the floating-point number.
     * @return A pair containing the parsed number and an error code.
     */
    template <std::floating_point T>
    std::pair<std::any, std::errc> parse_number(std::string_view str) {
        T value = T();
        auto [ptr, ec] =
            std::from_chars(str.data(), str.data() + str.size(), value);
        if (ec == std::errc() && ptr != str.data() + str.size()) {
            // Not all characters were consumed
            ec = std::errc::invalid_argument;
        }
        return {value, ec};
    }

    /**
     * @brief Parses an array size.
     *
     * An array size is a number that has a few special qualities: Negative
     * signs cannot be applied to them, no base prefixes are allowed, no type
     * suffixes are allowed, and they are always parsed as a `size_t` type.
     *
     * @return The parsed array size, or nullopt if the array size could not be
     * parsed.
     */
    std::optional<size_t> array_size();

    /**
     * @brief Parses a name.
     *
     * The first identifier should have been matched before calling this
     * function.
     *
     * A name is a sequence of identifiers separated by `::`. For example,
     * `foo::bar::baz` is a name with three identifiers: `foo`, `bar`, and
     * `baz`.
     *
     * @return A shared pointer to a Name object representing the parsed name,
     * or nullopt if a name could not be parsed.
     */
    std::optional<std::shared_ptr<Name>> name();

    // MARK: Modifiers

    /**
     * @brief Parses a single modifier.
     *
     * A modifier consists of an identifier, optionally followed by a set of
     * parentheses containing tokens.
     *
     * @return The parsed modifier, or nullopt if a modifier could not be
     * parsed.
     */
    std::optional<Modifier> modifier();

    /**
     * @brief Parses a list of modifiers.
     *
     * A modifier list starts with a `#` token, followed immediately by a set of
     * brackets containing a comma-separated list of modifiers.
     *
     * E.g. `#[mod1, mod2(arg1, arg2), mod3]` is a modifier list with three
     * modifiers: `mod1`, `mod2(arg1, arg2)`, and `mod3`.
     *
     * The `#` token should be consumed before calling this function.
     *
     * @return A vector of the modifiers that were successfully parsed,
     * or nullopt if the whole list could not be parsed.
     */
    std::optional<std::vector<Modifier>> modifier_list();

    // MARK: Expressions

    /**
     * @brief Parses a block expression.
     *
     * A block expression is a sequence of statements enclosed in braces.
     *
     * @param kind The kind of block being parsed.
     * @return A shared pointer to the parsed expression, or nullopt if the
     * expression could not be parsed.
     */
    std::optional<std::shared_ptr<Expr>> block(Expr::Block::Kind kind);

    /**
     * @brief Parses a conditional expression.
     *
     * A conditional expression is an expression that evaluates to one of two
     * values based on a condition.
     *
     * @return A shared pointer to the parsed expression, or nullopt if the
     * expression could not be parsed.
     */
    std::optional<std::shared_ptr<Expr>> conditional();

    /**
     * @brief Parses a loop expression.
     *
     * A loop expression is an expression that repeatedly executes a block of
     * code.
     * Includes loop-loops, while-loops, and do-while-loops.
     *
     * @return A shared pointer to the parsed expression, or nullopt if the
     * expression could not be parsed.
     */
    std::optional<std::shared_ptr<Expr>> loop();

    /**
     * @brief Parses grouping and tuple expressions.
     *
     * A grouping expression is an expression enclosed in parentheses, such as
     * `(a + b)`.
     *
     * A tuple expression is a comma-separated list of expressions enclosed in
     * parentheses, such as `(a, b, c)`. For 1-tuples, the syntax is `(a,)` to
     * avoid ambiguity with grouping expressions.
     *
     * @return A shared pointer to the parsed expression, or nullopt if the
     * expression could not be parsed.
     */
    std::optional<std::shared_ptr<Expr>> grouping_or_tuple();

    /**
     * @brief Parses an array literal expression.
     *
     * An array literal is a list of expressions enclosed in square brackets,
     * such as `[a, b, c]`.
     *
     * @return A shared pointer to the parsed expression, or nullopt if the
     * expression could not be parsed.
     */
    std::optional<std::shared_ptr<Expr>> array();

    /**
     * @brief Parses an object literal expression.
     *
     * An object literal is a list of key-value pairs enclosed in curly braces,
     * such as `{a: b, c: d}`.
     *
     * @return A shared pointer to the parsed expression, or nullopt if the
     * expression could not be parsed.
     */
    std::optional<std::shared_ptr<Expr>> object();

    /**
     * @brief Parses an instance initializer expression.
     *
     * Instance initializers are used to initialize instances of structs and
     * classes.
     * They begin with the `new` keyword, followed by a type annotation, and an
     * object literal to initialize the instance.
     *
     * @return std::optional<std::shared_ptr<Expr>> A shared pointer to the
     * parsed expression, or nullopt if the expression could not be parsed.
     */
    std::optional<std::shared_ptr<Expr>> new_instance();

    /**
     * @brief Parses an allocation expression.
     *
     * An allocation expression is used to manually allocate heap memory for
     * a type.
     * Includes `alloc type`, `alloc type with expr`, `alloc with expr`, and
     * `alloc for amount_expr of base_type`.
     *
     * @return A shared pointer to the parsed expression, or nullopt if the
     * expression could not be parsed.
     */
    std::optional<std::shared_ptr<Expr>> allocation();

    /**
     * @brief Parses a number literal expression.
     *
     * Number literals include integers and floats.
     *
     * @return A shared pointer to the parsed expression, or nullopt if the
     * expression could not be parsed.
     */
    std::optional<std::shared_ptr<Expr>> number_literal();

    /**
     * @brief Parses a primary expression.
     *
     * Primary expressions include literals, identifiers, and grouping
     * expressions.
     *
     * @return A shared pointer to the parsed expression, or nullopt if the
     * expression could not be parsed.
     */
    std::optional<std::shared_ptr<Expr>> primary();

    /**
     * @brief Parses a postfix expression.
     *
     * Postfix expressions include dot access, call expressions, and subscript
     * access.
     *
     * There is no specific class for postfix expressions, but they all have
     * higher precedence than unary expressions, and, thus, are handled together
     * in this function.
     *
     * @return A shared pointer to the parsed expression, or nullopt if the
     * expression could not be parsed.
     */
    std::optional<std::shared_ptr<Expr>> postfix();

    /**
     * @brief Parses a unary expression.
     *
     * Includes `-a`
     *
     * @return A shared pointer to the parsed expression, or nullopt if the
     * expression could not be parsed.
     */
    std::optional<std::shared_ptr<Expr>> unary();

    /**
     * @brief Parses a cast expression.
     *
     * Includes `a as T` where `T` is a type annotation.
     *
     * @return A shared pointer to the parsed expression, or nullopt if the
     * expression could not be parsed.
     */
    std::optional<std::shared_ptr<Expr>> cast();

    /**
     * @brief Parses a factor expression.
     *
     * Includes `a * b`, `a / b`, `a % b`
     *
     * @return A shared pointer to the parsed expression, or nullopt if the
     * expression could not be parsed.
     */
    std::optional<std::shared_ptr<Expr>> factor();

    /**
     * @brief Parses a term expression.
     *
     * Includes `a + b`, `a - b`
     *
     * @return A shared pointer to the parsed expression, or nullopt if the
     * expression could not be parsed.
     */
    std::optional<std::shared_ptr<Expr>> term();

    /**
     * @brief Parses a comparison expression.
     *
     * Includes `a < b`, `a > b`, `a <= b`, `a >= b`
     *
     * @return A shared pointer to the parsed expression, or nullopt if the
     * expression could not be parsed.
     */
    std::optional<std::shared_ptr<Expr>> comparison();

    /**
     * @brief Parses an equality expression.
     *
     * Includes `a == b`, `a != b`
     *
     * @return A shared pointer to the parsed expression, or nullopt if the
     * expression could not be parsed.
     */
    std::optional<std::shared_ptr<Expr>> equality();

    /**
     * @brief Parses a logical and expression.
     *
     * Logical and expressions include `a && b`.
     *
     * @return A shared pointer to the parsed expression, or nullopt if the
     * expression could not be parsed.
     */
    std::optional<std::shared_ptr<Expr>> logical_and();

    /**
     * @brief Parses a logical or expression.
     *
     * Logical or expressions include `a || b`.
     *
     * @return A shared pointer to the parsed expression, or nullopt if the
     * expression could not be parsed.
     */
    std::optional<std::shared_ptr<Expr>> logical_or();

    /**
     * @brief Parses an assignment expression.
     *
     * Assignment expressions assign an rvalue to an lvalue.
     * Unlike other binary expressions, assignment expressions are
     * right-associative and have their own class.
     *
     * @return A shared pointer to the parsed expression, or nullopt if the
     * expression could not be parsed.
     */
    std::optional<std::shared_ptr<Expr>> assignment();

    /**
     * @brief Parses an expression.
     *
     * An expression is a construct that evaluates to a value.
     *
     * @return A shared pointer to the parsed expression, or nullopt if the
     * expression could not be parsed.
     */
    std::optional<std::shared_ptr<Expr>> expression();

    // MARK: Statements

    /**
     * @brief Parses a variable statement.
     *
     * Includes both execution-space (let) variables and declaration-space
     * (static) variables. A variable statement introduces a new variable into
     * the current scope.
     *
     * @return A shared pointer to the parsed statement, or nullopt if the
     * statement could not be parsed.
     */
    std::optional<std::shared_ptr<Stmt>> variable_statement();

    /**
     * @brief Parses a field statement.
     *
     * A field statement is used in struct definitions to define a field of the
     * struct.
     *
     * @return std::optional<std::shared_ptr<Stmt>> A shared pointer to the
     * parsed statement, or nullopt if the statement could not be parsed.
     */
    std::optional<std::shared_ptr<Stmt>> field_statement();

    /**
     * @brief Parses a function statement.
     *
     * A function statement introduces a new function into the current scope.
     *
     * @return A shared pointer to the parsed statement, or nullopt if the
     * statement could not be parsed.
     */
    std::optional<std::shared_ptr<Stmt>> func_statement();

    /**
     * @brief Parses a module statement.
     *
     * A module statement explicitly names the module for the compilation unit.
     *
     * @return std::optional<std::shared_ptr<Stmt>> A shared pointer to the
     * parsed statement, or nullopt if the statement could not be parsed.
     */
    std::optional<std::shared_ptr<Stmt>> module_statement();

    /**
     * @brief Parses a namespace statement.
     *
     * A namespace statement introduces a new namespace into the current scope.
     *
     * @return A shared pointer to the parsed statement, or nullopt if the
     * statement could not be parsed.
     */
    std::optional<std::shared_ptr<Stmt>> namespace_statement();

    /**
     * @brief Parses an extern block statement.
     *
     * An extern block statement introduces a new extern block into the current
     * scope. Extern blocks are like namespaces, but they are used to declare
     * functions and variables that are defined in external libraries.
     *
     * @return std::optional<std::shared_ptr<Stmt>> A shared pointer to the
     * parsed statement, or nullopt if the statement could not be parsed.
     */
    std::optional<std::shared_ptr<Stmt>> extern_block_statement();

    /**
     * @brief Parses a typedef statement.
     *
     * A typedef statement defines a new type alias.
     *
     * @return A shared pointer to the parsed statement, or nullopt if the
     * statement could not be parsed.
     */
    std::optional<std::shared_ptr<Stmt>> typedef_statement();

    /**
     * @brief Parses a struct definition statement.
     *
     * A struct definition statement defines a new struct type.
     *
     * @return std::optional<std::shared_ptr<Stmt>> A shared pointer to the
     * parsed statement, or nullopt if the statement could not be parsed.
     */
    std::optional<std::shared_ptr<Stmt>> struct_def_statement();

    /**
     * @brief Parses a print statement.
     *
     * Print statements print a series of expressions to the console.
     * Print statements are temporary and will be removed in the future.
     *
     * @return A shared pointer to the parsed statement, or nullopt if the
     * statement could not be parsed.
     */
    std::optional<std::shared_ptr<Stmt>> print_statement();

    /**
     * @brief Parses a deallocation statement.
     *
     * Deallocation statements are used to manually deallocate heap memory that
     * was allocated with an allocation expression.
     *
     * Consists of the `dealloc` keyword followed by an expression representing
     * the memory to deallocate.
     *
     * @return A shared pointer to the parsed statement, or nullopt if the
     * statement could not be parsed.
     */
    std::optional<std::shared_ptr<Stmt>> dealloc_statement();

    /**
     * @brief Parses a panic statement.
     *
     * Panic statements cause the program to terminate with an error message.
     *
     * Consists of the `panic` keyword and, optionally, the `with` keyword
     * followed by a list of expressions to be printed as the error message.
     *
     * @return A shared pointer to the parsed statement, or nullopt if the
     * statement could not be parsed.
     */
    std::optional<std::shared_ptr<Stmt>> panic_statement();

    /**
     * @brief Parses a yield statement.
     *
     * Yield statements set the value to be yielded by a block expression.
     *
     * @return A shared pointer to the parsed statement, or nullopt if the
     * statement could not be parsed.
     */
    std::optional<std::shared_ptr<Stmt>> yield_statement();

    /**
     * @brief Parses an expression statement.
     *
     * An expression statement is a statement that consists of an expression.
     *
     * @return A shared pointer to the parsed statement, or nullopt if the
     * statement could not be parsed.
     */
    std::optional<std::shared_ptr<Stmt>> expression_statement();

    /**
     * @brief Parses a statement.
     *
     * A statement is the most basic construct in the language. Includes all
     * declarations, expressions, and control flow.
     *
     * @return A shared pointer to the parsed statement, or nullopt if the
     * statement could not be parsed.
     */
    std::optional<std::shared_ptr<Stmt>> statement();

    // MARK: Annotations

    /**
     * @brief Parses a type-of annotation.
     *
     * A type-of annotation consists of the `typeof` keyword followed by an
     * expression. E.g. `typeof(expr)`
     *
     * @return The parsed annotation, or nullopt if the annotation could not be
     * parsed.
     */
    std::optional<std::shared_ptr<Annotation>> type_of_annotation();

    /**
     * @brief Parses a named type annotation.
     *
     * A named type annotation consists of a name, which is a sequence of
     * identifiers separated by `::`. E.g. `foo::bar::baz`
     *
     * @return The parsed annotation, or nullopt if the annotation could not be
     * parsed.
     */
    std::optional<std::shared_ptr<Annotation::NameRef>> named_type_annotation();

    /**
     * @brief Parses a tuple annotation.
     *
     * A tuple annotation consists of a parenthesized, comma-separated list of
     * annotations. E.g. `(T1, T2, T3)`
     *
     * @return The parsed annotation, or nullopt if the annotation could not be
     * parsed.
     */
    std::optional<std::shared_ptr<Annotation::Tuple>> tuple_annotation();

    /**
     * @brief Parses an array annotation.
     *
     * An array annotation consists of a set of square brackets containing an
     * annotation for the element type and an array size. E.g. `[T; 3]`
     *
     * @return The parsed annotation, or nullopt if the annotation could not be
     * parsed.
     */
    std::optional<std::shared_ptr<Annotation::Array>> array_annotation();

    /**
     * @brief Parses an object annotation.
     *
     * An object annotation consists of a set of curly braces containing a
     * comma-separated list of field names and their corresponding annotations.
     * E.g. `{x: T1, y: T2}`
     *
     * @return The parsed annotation, or nullopt if the annotation could not be
     * parsed.
     */
    std::optional<std::shared_ptr<Annotation::Object>> object_annotation();

    /**
     * @brief Parses a type annotation.
     *
     * A type annotation is a construct that specifies the type of a variable.
     *
     * Note: an annotation is not a type. Types are resolved during semantic
     * analysis.
     *
     * @return A shared pointer to the parsed annotation, or nullopt if the
     * annotation could not be parsed.
     */
    std::optional<std::shared_ptr<Annotation>> annotation();

    /**
     * @brief Applies a modifier to the provided context.
     *
     * @param context The context to which the modifier will be applied.
     * @param modifier The modifier to apply.
     * @return bool True if the modifier was applied successfully, false
     * otherwise.
     */
    bool apply_context_modifier(
        std::shared_ptr<FrontendContext>& context, const Modifier& modifier
    );

    /**
     * @brief Parses the vector of tokens contained in the provided context into
     * an AST.
     *
     * Upon success, the parsed AST will be appended to the context's AST.
     */
    void run_parse(std::shared_ptr<FrontendContext>& context);

public:
    /**
     * @brief Parses the vector of tokens contained in the provided context into
     * an AST.
     *
     * The tokens will be moved from the context into the parser.
     * Upon success, the parsed AST will be appended to the context's AST.
     *
     * @param context The context containing the tokens to parse.
     */
    static void parse(std::shared_ptr<FrontendContext>& context);
};

} // namespace nico

#endif // NICO_CORE_PARSER_H
