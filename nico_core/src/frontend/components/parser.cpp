#include "nico_core/frontend/components/parser.h"

#include <cctype>
#include <cstdint>

#include "nico_core/shared/compile_mode.h"
#include "nico_core/shared/diagnostics.h"
#include "nico_core/shared/utils.h"

namespace nico {

bool Parser::is_at_end() const {
    return current >= tokens.size();
}

const std::shared_ptr<Token>& Parser::peek() const {
    if (is_at_end()) {
        return tokens.back();
    }
    return tokens.at(current);
}

const std::shared_ptr<Token>& Parser::previous() const {
    if (current == 0) {
        panic("No previous token.");
    }
    return tokens.at(current - 1);
}

const std::shared_ptr<Token>& Parser::advance() {
    if (!is_at_end()) {
        current++;
    }
    return tokens.at(current - 1);
}

bool Parser::match(const std::vector<Tok>& types) {
    for (const auto& type : types) {
        if (peek()->tok_type == type) {
            advance();
            return true;
        }
    }
    return false;
}

void Parser::synchronize_elements() {
    size_t nesting_level = 0;
    while (!is_at_end()) {
        if (peek()->tok_type == Tok::LParen ||
            peek()->tok_type == Tok::LSquare ||
            peek()->tok_type == Tok::LBrace) {
            nesting_level++;
        }
        else if (
            peek()->tok_type == Tok::RParen ||
            peek()->tok_type == Tok::RSquare || peek()->tok_type == Tok::RBrace
        ) {
            if (nesting_level > 0) {
                nesting_level--;
            }
            else {
                // Unmatched closing token, we can stop here.
                return;
            }
        }
        else if (peek()->tok_type == Tok::Comma && nesting_level == 0) {
            // Found a comma at the top level, we can stop here.
            return;
        }
        advance();
    }
}

void Parser::synchronize_statements() {
    size_t nesting_level = 0;
    while (!is_at_end()) {
        if (peek()->tok_type == Tok::LParen ||
            peek()->tok_type == Tok::LSquare ||
            peek()->tok_type == Tok::LBrace ||
            peek()->tok_type == Tok::Indent) {
            nesting_level++;
        }
        else if (
            peek()->tok_type == Tok::RParen ||
            peek()->tok_type == Tok::RSquare ||
            peek()->tok_type == Tok::RBrace || peek()->tok_type == Tok::Dedent
        ) {
            if (nesting_level > 0) {
                nesting_level--;
            }
            else {
                // Unmatched closing token, we can stop here.
                return;
            }
        }
        else if (
            tokens::is_stmt_starting_keyword(peek()->tok_type) &&
            nesting_level == 0
        ) {
            // Found the start of a new statement at the top level, we can stop
            // here.
            return;
        }
        advance();
    }
}

std::shared_ptr<Token>
Parser::binary_op_from_compound_op(const std::shared_ptr<Token>& compound_op) {
    Tok binary_op_type;
    switch (compound_op->tok_type) {
    case Tok::PlusEq:
        binary_op_type = Tok::Plus;
        break;
    case Tok::MinusEq:
        binary_op_type = Tok::Minus;
        break;
    case Tok::StarEq:
        binary_op_type = Tok::Star;
        break;
    case Tok::SlashEq:
        binary_op_type = Tok::Slash;
        break;
    case Tok::PercentEq:
        binary_op_type = Tok::Percent;
        break;
    default:
        panic(
            "Expected compound assignment operator; got " +
            std::string(compound_op->lexeme) + "."
        );
    }
    // Create a new token for the binary operator, adjusting length to
    // exclude
    // '='
    auto binary_op_loc = compound_op->location;
    binary_op_loc.length -= 1;
    return std::make_shared<Token>(binary_op_type, binary_op_loc);
}

// MARK: Modifiers

std::optional<Modifier> Parser::modifier() {
    if (peek()->tok_type == Tok::Identifier ||
        tokens::is_keyword(peek()->tok_type)) {
        auto identifier_tok = advance();
        std::vector<std::shared_ptr<Token>> args;
        if (match({Tok::LParen})) {
            // Modifier arguments are special.
            // Rather than being a comma separate list of expressions,
            // they are just a list of tokens that are passed verbatim to
            // the modifier.
            while (!match({Tok::RParen})) {
                if (is_at_end()) {
                    panic("Unterminated modifier arguments.");
                    return std::nullopt;
                }
                args.push_back(advance());
            }
        }
        return Modifier(identifier_tok, std::move(args));
    }
    else {
        Diagnostics::inst().emit_error(
            Err::NotAModifier,
            "Expected an identifier-like token here.",
            peek()->location
        );
        return std::nullopt;
    }
}

std::optional<std::vector<Modifier>> Parser::modifier_list() {
    advance(); // Consume the `[` token.
    std::vector<Modifier> modifiers;
    do {
        auto mod = modifier();
        if (!mod) {
            synchronize_elements();
        }
        else {
            modifiers.push_back(*mod);
        }
    } while (match({Tok::Comma}));

    if (!match({Tok::RSquare})) {
        Diagnostics::inst().emit_error(
            Err::UnexpectedToken,
            "Expected ']' after modifier list.",
            peek()->location
        );
        return std::nullopt;
    }
    return modifiers;
}

// MARK: Expressions

std::optional<std::shared_ptr<Expr>> Parser::block(Expr::Block::Kind kind) {
    Tok closing_token_type;
    bool is_unsafe = previous()->tok_type == Tok::KwUnsafe;

    if (peek()->tok_type == Tok::Indent) {
        closing_token_type = Tok::Dedent;
    }
    else if (peek()->tok_type == Tok::LBrace) {
        closing_token_type = Tok::RBrace;
    }
    else if (peek()->tok_type == Tok::Colon) {
        Diagnostics::inst().emit_error(
            Err::ColonInsteadOfIndent,
            "Unexpected `:` after `block` keyword.",
            peek()->location
        );
        Diagnostics::inst().emit_note(
            "Indentation is possibly ignored here. Consider using `{` for "
            "this "
            "block or using indentation for the surrounding scope."
        );
        return std::nullopt;
    }
    else {
        Diagnostics::inst().emit_error(
            Err::NotABlock,
            "Expected '{' or an indent to start a block expression.",
            peek()->location
        );
        return std::nullopt;
    }
    auto opening_tok = advance();

    std::vector<std::shared_ptr<Stmt::IExecAllowed>> statements;
    while (!match({closing_token_type})) {
        auto stmt = statement();
        if (!stmt) {
            synchronize_statements();
            continue;
        }
        auto exec_allowed_stmt =
            std::dynamic_pointer_cast<Stmt::IExecAllowed>(*stmt);
        if (!exec_allowed_stmt) {
            Diagnostics::inst().emit_error(
                Err::NonExecAllowedStmt,
                "Block expression does not allow this kind of statement.",
                stmt.value()->location
            );
            Diagnostics::inst().emit_note(
                "Only execution-space statements are allowed in block "
                "expressions. Declarations must be made outside of block "
                "expressions."
            );
            continue;
        }
        statements.push_back(exec_allowed_stmt);
    }

    return std::make_shared<Expr::Block>(
        opening_tok,
        std::move(statements),
        kind,
        is_unsafe
    );
}

std::optional<std::shared_ptr<Expr>> Parser::conditional() {
    auto if_kw = previous();
    bool implicit_else = false;

    // Handle the condition.
    auto condition = expression();
    if (!condition)
        return std::nullopt;

    // Handle the 'then' branch.
    std::optional<std::shared_ptr<Expr>> then_branch;
    if (peek()->tok_type == Tok::Indent || peek()->tok_type == Tok::LBrace) {
        then_branch = block(Expr::Block::Kind::Plain);
    }
    else if (match({Tok::KwThen})) {
        then_branch = expression();
    }
    else if (peek()->tok_type == Tok::Colon) {
        Diagnostics::inst().emit_error(
            Err::ColonInsteadOfIndent,
            "Unexpected `:` after condition clause.",
            peek()->location
        );
        Diagnostics::inst().emit_note(
            "Indentation is possibly ignored here. Consider using `{` for "
            "this "
            "block or using indentation for the surrounding scope."
        );
        return std::nullopt;
    }
    else {
        Diagnostics::inst().emit_error(
            Err::ConditionalWithoutThenOrBlock,
            "Conditional expression requires `then` keyword or a block.",
            peek()->location
        );
        return std::nullopt;
    }

    if (!then_branch)
        return std::nullopt;

    // Handle the optional 'else' branch.
    std::optional<std::shared_ptr<Expr>> else_branch = std::nullopt;
    if (match({Tok::KwElse})) {
        if (peek()->tok_type == Tok::Indent ||
            peek()->tok_type == Tok::LBrace) {
            else_branch = block(Expr::Block::Kind::Plain);
        }
        else {
            else_branch = expression();
        }
        if (!else_branch)
            return std::nullopt;
    }
    else {
        // If there is no `else` keyword, we inject a void value.
        else_branch = std::make_shared<Expr::Literal>(
            std::make_shared<Token>(Tok::Void, if_kw->location)
        );
        implicit_else = true;
    }

    return std::make_shared<Expr::Conditional>(
        if_kw,
        *condition,
        *then_branch,
        *else_branch,
        implicit_else
    );
}

std::optional<std::shared_ptr<Expr>> Parser::loop() {
    auto loop_kw = previous();
    std::optional<std::shared_ptr<Expr>> condition;
    std::optional<std::shared_ptr<Expr>> expr_body;
    bool loops_once = false;

    if (loop_kw->tok_type == Tok::KwLoop) {
        // Loop-loops always run at least once.
        loops_once = true;
        if (peek()->tok_type == Tok::Indent ||
            peek()->tok_type == Tok::LBrace) {
            expr_body = block(Expr::Block::Kind::Loop);
        }
        else {
            expr_body = expression();
        }
        if (!expr_body)
            return std::nullopt;
    }
    else if (loop_kw->tok_type == Tok::KwWhile) {
        // Parse the condition.
        condition = expression();
        if (!condition)
            return std::nullopt;
        if (peek()->tok_type == Tok::Indent ||
            peek()->tok_type == Tok::LBrace) {
            expr_body = block(Expr::Block::Kind::Loop);
        }
        else if (match({Tok::KwDo})) {
            expr_body = expression();
        }
        else if (peek()->tok_type == Tok::Colon) {
            Diagnostics::inst().emit_error(
                Err::ColonInsteadOfIndent,
                "Unexpected `:` after while loop condition.",
                peek()->location
            );
            Diagnostics::inst().emit_note(
                "Indentation is possibly ignored here. Consider using `{` "
                "for "
                "this "
                "block or using indentation for the surrounding scope."
            );
            return std::nullopt;
        }
        else {
            Diagnostics::inst().emit_error(
                Err::WhileLoopWithoutDoOrBlock,
                "While loop requires `do` keyword or a block.",
                peek()->location
            );
            return std::nullopt;
        }
        if (!expr_body)
            return std::nullopt;

        // If the condition is literally `true`...
        if (auto literal =
                std::dynamic_pointer_cast<Expr::Literal>(*condition)) {
            if (literal->token->lexeme == "true") {
                // Treat this like a loop-loop
                loops_once = true;
                condition = std::nullopt;
            }
        }
    }
    else if (loop_kw->tok_type == Tok::KwDo) {
        // Do-while loops always run at least once.
        loops_once = true;
        if (peek()->tok_type == Tok::Indent ||
            peek()->tok_type == Tok::LBrace) {
            expr_body = block(Expr::Block::Kind::Loop);
        }
        else if (peek()->tok_type == Tok::Colon) {
            Diagnostics::inst().emit_error(
                Err::ColonInsteadOfIndent,
                "Unexpected `:` after `do` keyword.",
                peek()->location
            );
            Diagnostics::inst().emit_note(
                "Indentation is possibly ignored here. Consider using `{` "
                "for "
                "this "
                "block or using indentation for the surrounding scope."
            );
            return std::nullopt;
        }
        else {
            expr_body = expression();
        }
        if (!expr_body)
            return std::nullopt;

        // Check for the `while` keyword.
        if (!match({Tok::KwWhile})) {
            Diagnostics::inst().emit_error(
                Err::DoWhileLoopWithoutWhile,
                "`do` must be followed by `while`.",
                peek()->location
            );
            return std::nullopt;
        }
        // Parse the condition.
        condition = expression();
        if (!condition)
            return std::nullopt;
        // If the condition is literally `true`...
        if (auto literal =
                std::dynamic_pointer_cast<Expr::Literal>(*condition)) {
            if (literal->token->lexeme == "true") {
                // Treat this like a loop-loop
                condition = std::nullopt;
            }
        }
    }
    else {
        panic("Unexpected loop keyword.");
    }

    // The body must be a block.
    // If it is not a block, we wrap it in one.
    std::shared_ptr<Expr::Block> body =
        std::dynamic_pointer_cast<Expr::Block>(expr_body.value());
    if (!body) {
        body = std::make_shared<Expr::Block>(
            loop_kw,
            std::vector<std::shared_ptr<Stmt::IExecAllowed>>{
                std::make_shared<Stmt::Expression>(expr_body.value())
            },
            Expr::Block::Kind::Loop
        );
    }

    return std::make_shared<Expr::Loop>(loop_kw, body, condition, loops_once);
}

std::optional<std::shared_ptr<Expr>> Parser::grouping_or_tuple() {
    // Grouping or tuple expression.
    auto lparen = previous();
    std::vector<std::shared_ptr<Expr>> elements;
    if (match({Tok::RParen})) {
        // Empty tuple
        return std::make_shared<Expr::Tuple>(lparen, std::move(elements));
    }
    bool comma_matched = false;
    do {
        if (peek()->tok_type == Tok::RParen) {
            // We allow trailing commas.
            break;
        }
        auto expr = expression();
        if (!expr) {
            synchronize_elements();
        }
        else {
            elements.push_back(*expr);
        }
        comma_matched = match({Tok::Comma});
    } while (comma_matched);

    if (!match({Tok::RParen})) {
        Diagnostics::inst().emit_error(
            Err::UnexpectedToken,
            "Expected `)` after expression grouping.",
            peek()->location
        );
        return std::nullopt;
    }

    if (elements.size() == 1 && !comma_matched) {
        // Just a parenthesized expression
        return elements[0];
    }
    else {
        return std::make_shared<Expr::Tuple>(lparen, std::move(elements));
    }
}

std::optional<std::shared_ptr<Expr>> Parser::array() {
    // Array literal
    auto lsquare = previous();
    std::vector<std::shared_ptr<Expr>> elements;
    if (match({Tok::RSquare})) {
        // Empty array
        return std::make_shared<Expr::Array>(lsquare, std::move(elements));
    }
    bool comma_matched = false;
    do {
        if (peek()->tok_type == Tok::RSquare) {
            // We allow trailing commas.
            break;
        }
        auto expr = expression();
        if (!expr) {
            synchronize_elements();
        }
        else {
            elements.push_back(*expr);
        }
        comma_matched = match({Tok::Comma});
    } while (comma_matched);

    if (!match({Tok::RSquare})) {
        Diagnostics::inst().emit_error(
            Err::UnexpectedToken,
            "Expected `]` after array literal.",
            peek()->location
        );
        return std::nullopt;
    }

    return std::make_shared<Expr::Array>(lsquare, std::move(elements));
}

std::optional<std::shared_ptr<Expr>> Parser::object() {
    // Object
    auto lbrace = previous();
    std::vector<Expr::Object::Field> fields;

    do {
        if (peek()->tok_type == Tok::RBrace) {
            // We allow trailing commas.
            break;
        }

        Binding::Mutability mutability = Binding::Mutability::None;
        if (match({Tok::KwMut})) {
            mutability = Binding::Mutability::Mut;
        }
        else if (match({Tok::KwVar})) {
            mutability = Binding::Mutability::Var;
        }

        if (!match({Tok::Identifier})) {
            Diagnostics::inst().emit_error(
                Err::NotAnIdentifier,
                "Expected an identifier for the field name in object "
                "literal.",
                peek()->location
            );
            synchronize_elements();
            continue;
        }
        auto field_token = previous();
        if (!match({Tok::Colon})) {
            Diagnostics::inst().emit_error(
                Err::UnexpectedToken,
                "Expected a colon after the field name in object literal.",
                peek()->location
            );
            synchronize_elements();
            continue;
        }
        auto expr = expression();
        if (!expr) {
            synchronize_elements();
        }
        else {
            fields.emplace_back(mutability, field_token, *expr);
        }

    } while (match({Tok::Comma}));

    if (!match({Tok::RBrace})) {
        Diagnostics::inst().emit_error(
            Err::UnexpectedToken,
            "Expected `}` after object literal.",
            peek()->location
        );
        return std::nullopt;
    }

    return std::make_shared<Expr::Object>(lbrace, std::move(fields));
}

std::optional<std::shared_ptr<Expr>> Parser::new_instance() {
    auto new_kw = previous();
    if (!match({Tok::Identifier})) {
        Diagnostics::inst().emit_error(
            Err::NotANamedType,
            "Expected a named type after `new` keyword.",
            peek()->location
        );
        return std::nullopt;
    }
    auto type_annotation = named_type_annotation();
    if (!type_annotation) {
        return std::nullopt;
    }

    if (!match({Tok::LBrace})) {
        Diagnostics::inst().emit_error(
            Err::UnexpectedToken,
            "Expected `{` after type annotation in instance initializer.",
            peek()->location
        );
        return std::nullopt;
    }

    Dictionary<std::string, std::shared_ptr<Expr>> provided_args;
    // Parse the field initializer list.
    do {
        if (peek()->tok_type == Tok::RBrace) {
            // We allow trailing commas.
            break;
        }

        if (!match({Tok::Identifier})) {
            Diagnostics::inst().emit_error(
                Err::NotAnIdentifier,
                "Expected an identifier for the field name in object "
                "literal.",
                peek()->location
            );
            synchronize_elements();
            continue;
        }
        auto field_token = previous();
        if (!match({Tok::Colon})) {
            Diagnostics::inst().emit_error(
                Err::UnexpectedToken,
                "Expected a colon after the field name in object literal.",
                peek()->location
            );
            synchronize_elements();
            continue;
        }
        auto expr = expression();
        if (!expr) {
            synchronize_elements();
        }
        else {
            provided_args.insert(std::string(field_token->lexeme), *expr);
        }

    } while (match({Tok::Comma}));

    if (!match({Tok::RBrace})) {
        Diagnostics::inst().emit_error(
            Err::UnexpectedToken,
            "Expected `}` after object literal.",
            peek()->location
        );
        return std::nullopt;
    }

    return std::make_shared<Expr::NewInst>(
        new_kw,
        *type_annotation,
        std::move(provided_args)
    );
}

std::optional<std::shared_ptr<Expr>> Parser::allocation() {
    auto alloc_kw = previous();

    // Check for 'for' keyword (dynamic array allocation).
    if (match({Tok::KwFor})) {
        // `alloc for <amount_expr> of <type_annotation>`

        // Parse the amount expression.
        auto amount_expr = expression();
        if (!amount_expr)
            return std::nullopt;
        // Check for 'of' keyword.
        if (!match({Tok::KwOf})) {
            Diagnostics::inst().emit_error(
                Err::AllocForWithoutOf,
                "Expected `of` keyword after amount expression after "
                "`alloc "
                "for`.",
                peek()->location
            );
            return std::nullopt;
        }
        // Parse the type annotation.
        auto type_annotation = annotation();
        if (!type_annotation)
            return std::nullopt;
        return std::make_shared<Expr::Alloc>(
            alloc_kw,
            type_annotation,
            std::nullopt,
            amount_expr
        );
    }
    else if (match({Tok::KwWith})) {
        // `alloc with <init_expr>`

        // Parse the initialization expression.
        auto init_expr = expression();
        if (!init_expr)
            return std::nullopt;
        return std::make_shared<Expr::Alloc>(alloc_kw, std::nullopt, init_expr);
    }
    else {
        // `alloc <type_annotation> [with <init_expr>]`

        // Parse the type annotation.
        auto type_annotation = annotation();
        if (!type_annotation)
            return std::nullopt;
        std::optional<std::shared_ptr<Expr>> init_expr = std::nullopt;
        if (match({Tok::KwWith})) {
            // Parse the initialization expression.
            init_expr = expression();
            if (!init_expr)
                return std::nullopt;
        }
        return std::make_shared<Expr::Alloc>(
            alloc_kw,
            type_annotation,
            init_expr
        );
    }
}

std::optional<size_t> Parser::array_size() {
    if (peek()->tok_type != Tok::IntDefault) {
        Diagnostics::inst().emit_error(
            Err::NaturalNumberWithoutIntDefaultToken,
            "Expected a non-negative integer without a sign or type suffix.",
            peek()->location
        );
        return std::nullopt;
    }
    std::string numeric_string;
    auto lexeme = peek()->lexeme;
    for (size_t i = 0; i < lexeme.size(); i++) {
        if (lexeme[i] == '_') {
            continue;
        }
        else if (!std::isdigit(lexeme[i])) {
            Diagnostics::inst().emit_error(
                Err::AlphaCharInArraySize,
                "Array size contains non-digit characters.",
                peek()->location
            );
            Diagnostics::inst().emit_note(
                "Only base-10 digits (0-9) and underscores are allowed in "
                "this "
                "number."
            );
            return std::nullopt;
        }
        numeric_string += lexeme[i];
    }
    advance();
    auto token = previous();
    auto [any_val, ec] = parse_number<size_t>(numeric_string, 10);

    if (ec == std::errc::result_out_of_range) {
        Diagnostics::inst().emit_error(
            Err::ArraySizeTooLarge,
            "Array size is too large.",
            previous()->location
        );
        return std::nullopt;
    }
    else if (ec != std::errc()) {
        panic("Number in unexpected format.");
        return std::nullopt;
    }
    token->literal = any_val;
    token->tok_type = Tok::ArraySize;
    return std::any_cast<size_t>(any_val);
}

std::optional<std::shared_ptr<Name>> Parser::name() {
    std::shared_ptr<Token> identifier = previous();
    if (identifier->tok_type != Tok::Identifier) {
        panic(
            "Attempted to parse a name, but previous token is not an "
            "identifier."
        );
    }
    auto name = std::make_shared<Name>(identifier);

    while (match({Tok::ColonColon})) {
        if (!match({Tok::Identifier})) {
            Diagnostics::inst().emit_error(
                Err::NotAnIdentifier,
                "Expected an identifier after `::`.",
                peek()->location
            );
            return std::nullopt;
        }
        name = std::make_shared<Name>(name, previous());
    }
    return name;
}

std::optional<std::shared_ptr<Expr>> Parser::number_literal() {
    std::string numeric_string;
    if (current > 0 && previous()->tok_type == Tok::Negative) {
        if (tokens::is_unsigned_integer(peek()->tok_type)) {
            Diagnostics::inst().emit_error(
                Err::NegativeOnUnsignedLiteral,
                "Cannot use unary `-` on unsigned integer literal.",
                previous()->location
            );
            return std::nullopt;
        }
        numeric_string += "-";
    }
    auto lexeme = peek()->lexeme;
    int base = 10;
    int start_index = 0;
    if (lexeme.starts_with("0b")) {
        base = 2;
        start_index = 2;
    }
    else if (lexeme.starts_with("0x")) {
        base = 16;
        start_index = 2;
    }
    else if (lexeme.starts_with("0o")) {
        base = 8;
        start_index = 2;
    }
    for (size_t i = start_index; i < lexeme.size(); i++) {
        if (lexeme[i] != '_') {
            numeric_string += lexeme[i];
        }
    }

    advance();
    auto token = previous();
    std::pair<std::any, std::errc> parse_result;

    switch (token->tok_type) {
    case Tok::Int8:
        parse_result = parse_number<int8_t>(numeric_string, base);
        break;
    case Tok::Int16:
        parse_result = parse_number<int16_t>(numeric_string, base);
        break;
    case Tok::Int32:
        parse_result = parse_number<int32_t>(numeric_string, base);
        break;
    case Tok::Int64:
        parse_result = parse_number<int64_t>(numeric_string, base);
        break;
    case Tok::UInt8:
        parse_result = parse_number<uint8_t>(numeric_string, base);
        break;
    case Tok::UInt16:
        parse_result = parse_number<uint16_t>(numeric_string, base);
        break;
    case Tok::UInt32:
        parse_result = parse_number<uint32_t>(numeric_string, base);
        break;
    case Tok::UInt64:
        parse_result = parse_number<uint64_t>(numeric_string, base);
        break;
    case Tok::Float32:
        parse_result = parse_number<float>(numeric_string);
        break;
    case Tok::Float64:
        parse_result = parse_number<double>(numeric_string);
        break;
    case Tok::IntDefault:
        token->tok_type = Tok::Int32;
        parse_result = parse_number<int32_t>(numeric_string, base);
        break;
    case Tok::FloatDefault:
        token->tok_type = Tok::Float64;
        parse_result = parse_number<double>(numeric_string);
        break;
    default:
        panic("Unexpected token type.");
        return std::nullopt;
    }

    auto [any_val, ec] = parse_result;
    if (ec == std::errc::result_out_of_range) {
        Diagnostics::inst().emit_error(
            Err::NumberOutOfRange,
            "Numeric literal is out of range for its type.",
            previous()->location
        );
        return std::nullopt;
    }
    else if (ec != std::errc()) {
        panic("Number in unexpected format.");
        return std::nullopt;
    }
    token->literal = any_val;
    return std::make_shared<Expr::Literal>(token);
}

std::optional<std::shared_ptr<Expr>> Parser::primary() {
    if (tokens::is_number(peek()->tok_type)) {
        return number_literal();
    }
    if (match({Tok::Bool, Tok::Str, Tok::Nullptr, Tok::Void})) {
        return std::make_shared<Expr::Literal>(previous());
    }
    if (match({Tok::Identifier})) {
        auto name_opt = name();
        if (!name_opt)
            return std::nullopt;
        return std::make_shared<Expr::NameRef>(*name_opt);
    }
    if (match({Tok::KwBlock, Tok::KwUnsafe})) {
        return block(Expr::Block::Kind::Plain);
    }
    if (match({Tok::KwIf})) {
        return conditional();
    }
    if (match({Tok::KwLoop, Tok::KwWhile, Tok::KwDo})) {
        return loop();
    }
    if (match({Tok::KwSizeof})) {
        auto token = previous();
        auto anno = annotation();
        if (!anno)
            return std::nullopt;
        return std::make_shared<Expr::SizeOf>(token, *anno);
    }
    if (match({Tok::KwAlloc})) {
        return allocation();
    }
    if (match({Tok::KwNew})) {
        return new_instance();
    }
    if (match({Tok::LParen})) {
        return grouping_or_tuple();
    }
    if (match({Tok::LSquare})) {
        return array();
    }
    if (match({Tok::LBrace})) {
        return object();
    }

    if (repl_mode && peek()->tok_type == Tok::Eof) {
        incomplete_statement = true;
    }
    else {
        Diagnostics::inst().emit_error(
            Err::NotAnExpression,
            "Expected expression.",
            advance()->location
        );
    }
    return std::nullopt;
}

std::optional<std::shared_ptr<Expr>> Parser::postfix() {
    auto left = primary();
    if (!left)
        return std::nullopt;
    while (match({Tok::Dot, Tok::LParen, Tok::LSquare})) {
        if (previous()->tok_type == Tok::Dot) {
            auto op = previous();
            if (match({Tok::TupleIndex, Tok::Identifier})) {
                left = std::make_shared<Expr::Access>(*left, op, previous());
            }
            else {
                Diagnostics::inst().emit_error(
                    Err::UnexpectedTokenAfterDot,
                    "Expected identifier or integer after `.`.",
                    peek()->location
                );
                return std::nullopt;
            }
        }
        else if (previous()->tok_type == Tok::LSquare) {
            auto op = previous();
            auto index_expr = expression();
            if (!index_expr)
                return std::nullopt;
            if (!match({Tok::RSquare})) {
                Diagnostics::inst().emit_error(
                    Err::UnexpectedToken,
                    "Expected `]` after array subscript.",
                    peek()->location
                );
                return std::nullopt;
            }
            left = std::make_shared<Expr::Subscript>(*left, op, *index_expr);
        }
        else if (previous()->tok_type == Tok::LParen) {
            auto l_paren = previous();
            std::vector<std::shared_ptr<Expr>> pos_args;
            Dictionary<std::string, std::shared_ptr<Expr>> named_args;
            bool has_named_args = false;
            do {
                if (peek()->tok_type == Tok::RParen) {
                    // Allow trailing commas.
                    break;
                }
                if (peek()->tok_type == Tok::Identifier &&
                    tokens.at(current + 1)->tok_type == Tok::Colon) {
                    // This token definitely exists because there is a
                    // guaranteed `)` from the lexer.
                    has_named_args = true;
                    // Definitely a named argument.
                    auto name_token = advance(); // Consume identifier
                    advance();                   // Consume ':'
                    auto expr = expression();
                    if (!expr)
                        return std::nullopt;
                    named_args.insert(std::string(name_token->lexeme), *expr);
                }
                else {
                    // Not a named argument, just a normal positional
                    // argument.
                    auto expr = expression();
                    if (!expr)
                        return std::nullopt;
                    pos_args.push_back(*expr);
                    if (has_named_args) {
                        Diagnostics::inst().emit_error(
                            Err::PosArgumentAfterNamedArgument,
                            "Positional arguments cannot follow named "
                            "arguments.",
                            expr->get()->location
                        );
                        return std::nullopt;
                    }
                }
            } while (match({Tok::Comma}));
            if (!match({Tok::RParen})) {
                Diagnostics::inst().emit_error(
                    Err::UnexpectedToken,
                    "Expected `)` after arguments in function call.",
                    peek()->location
                );
                return std::nullopt;
            }
            left = std::make_shared<Expr::Call>(
                *left,
                l_paren,
                std::move(pos_args),
                std::move(named_args)
            );
        }
    }
    return left;
}

std::optional<std::shared_ptr<Expr>> Parser::unary() {
    if (match({Tok::Minus})) {
        auto token = previous();
        token->tok_type = Tok::Negative;
        auto right = unary();
        if (!right)
            return std::nullopt;
        else if (tokens::is_signed_number(previous()->tok_type))
            // number_literal already handles the negation.
            return right;

        return std::make_shared<Expr::Unary>(token, *right);
    }
    if (match({Tok::KwNot, Tok::Bang})) {
        auto token = previous();
        auto right = unary();
        if (!right)
            return std::nullopt;
        return std::make_shared<Expr::Unary>(token, *right);
    }
    if (match({Tok::Caret})) {
        auto token = previous();
        auto right = unary();
        if (!right)
            return std::nullopt;
        return std::make_shared<Expr::Deref>(token, *right);
    }
    bool has_var = match({Tok::KwVar});
    if (match({Tok::At, Tok::Amp})) {
        auto token = previous();
        auto right = unary();
        if (!right)
            return std::nullopt;
        return std::make_shared<Expr::Address>(token, *right, has_var);
    }
    else if (has_var) {
        Diagnostics::inst().emit_error(
            Err::UnexpectedVarInExpression,
            "`var` must be followed by address-of operator `@` or `&`.",
            peek()->location
        );
        return std::nullopt;
    }
    return postfix();
}

std::optional<std::shared_ptr<Expr>> Parser::cast() {
    auto left = unary();
    if (!left)
        return std::nullopt;
    while (match({Tok::KwAs})) {
        auto as_token = previous();
        auto anno = annotation();
        if (!anno)
            return std::nullopt;
        left = std::make_shared<Expr::Cast>(*left, as_token, *anno);
    }
    return left;
}

std::optional<std::shared_ptr<Expr>> Parser::factor() {
    auto left = cast();
    if (!left)
        return std::nullopt;
    while (match({Tok::Star, Tok::Slash, Tok::Percent})) {
        auto op = previous();
        auto right = cast();
        if (!right)
            return std::nullopt;
        left = std::make_shared<Expr::Binary>(*left, op, *right);
    }
    return left;
}

std::optional<std::shared_ptr<Expr>> Parser::term() {
    auto left = factor();
    if (!left)
        return std::nullopt;
    while (match({Tok::Plus, Tok::Minus})) {
        auto op = previous();
        auto right = factor();
        if (!right)
            return std::nullopt;
        left = std::make_shared<Expr::Binary>(*left, op, *right);
    }
    return left;
}

std::optional<std::shared_ptr<Expr>> Parser::comparison() {
    auto left = term();
    if (!left)
        return std::nullopt;
    while (match({Tok::Lt, Tok::Gt, Tok::LtEq, Tok::GtEq})) {
        auto op = previous();
        auto right = term();
        if (!right)
            return std::nullopt;
        left = std::make_shared<Expr::Binary>(*left, op, *right);
    }
    return left;
}

std::optional<std::shared_ptr<Expr>> Parser::equality() {
    auto left = comparison();
    if (!left)
        return std::nullopt;
    while (match({Tok::EqEq, Tok::BangEq})) {
        auto op = previous();
        auto right = comparison();
        if (!right)
            return std::nullopt;
        left = std::make_shared<Expr::Binary>(*left, op, *right);
    }
    return left;
}

std::optional<std::shared_ptr<Expr>> Parser::logical_and() {
    auto left = equality();
    if (!left)
        return std::nullopt;
    while (match({Tok::KwAnd})) {
        auto op = previous();
        auto right = equality();
        if (!right)
            return std::nullopt;
        left = std::make_shared<Expr::Logical>(*left, op, *right);
    }
    return left;
}

std::optional<std::shared_ptr<Expr>> Parser::logical_or() {
    auto left = logical_and();
    if (!left)
        return std::nullopt;
    while (match({Tok::KwOr})) {
        auto op = previous();
        auto right = logical_and();
        if (!right)
            return std::nullopt;
        left = std::make_shared<Expr::Logical>(*left, op, *right);
    }
    return left;
}

std::optional<std::shared_ptr<Expr>> Parser::assignment() {
    auto left = logical_or();
    if (!left)
        return std::nullopt;
    if (match({Tok::Eq})) {
        auto op = previous();
        auto right = assignment();
        if (!right)
            return std::nullopt;
        return std::make_shared<Expr::Assign>(*left, op, *right);
    }
    else if (
        match(
            {Tok::PlusEq,
             Tok::MinusEq,
             Tok::StarEq,
             Tok::SlashEq,
             Tok::PercentEq}
        )
    ) {
        auto op = previous();
        auto right = assignment();
        if (!right)
            return std::nullopt;

        auto binary_op_token = binary_op_from_compound_op(op);
        auto binary_expr =
            std::make_shared<Expr::Binary>(*left, binary_op_token, *right);
        return std::make_shared<Expr::Assign>(
            *left,
            std::make_shared<Token>(Tok::Eq, op->location),
            binary_expr
        );
    }
    return left;
}

std::optional<std::shared_ptr<Expr>> Parser::expression() {
    return assignment();
}

// MARK: Statements

std::optional<std::shared_ptr<Stmt>> Parser::variable_statement() {
    auto start_token = previous();
    // Check for `var`
    bool has_var = match({Tok::KwVar});

    // Get identifier
    if (!match({Tok::Identifier})) {
        Diagnostics::inst().emit_error(
            Err::NotAnIdentifier,
            "Expected identifier in declaration.",
            previous()->location
        );
        return std::nullopt;
    }
    auto identifier = previous();

    if (match({Tok::ColonColon})) {
        Diagnostics::inst().emit_error(
            Err::DeclarationIdentWithColonColon,
            "Declaration identifier cannot contain `::`.",
            previous()->location
        );
        return std::nullopt;
    }

    // Check for type annotation
    std::optional<std::shared_ptr<Annotation>> anno = std::nullopt;
    if (match({Tok::Colon})) {
        anno = annotation();
        if (!anno) {
            // At this point, an error has already been logged.
            return std::nullopt;
        }
    }

    // Get expression
    std::optional<std::shared_ptr<Expr>> expr = std::nullopt;
    if (match({Tok::Eq})) {
        expr = expression();
        if (!expr) {
            // At this point, an error has already been logged.
            return std::nullopt;
        }

        if (start_token->tok_type == Tok::KwStatic &&
            !expr.value()->is_constant()) {

            Diagnostics::inst().emit_error(
                Err::NonCompileTimeExpr,
                "Static variable initializer is not a compile-time "
                "constant.",
                previous()->location
            );
            Diagnostics::inst().emit_note(
                "Static variables must be initialized with compile-time "
                "constant "
                "expressions."
            );
            return std::nullopt;
        }
    }

    // If expr and annotation are both nullopt, we have an error.
    if (!expr && !anno) {
        Diagnostics::inst().emit_error(
            Err::VariableWithoutTypeOrValue,
            "Variable declaration must have a type annotation or value.",
            peek()->location
        );
        return std::nullopt;
    }

    if (start_token->tok_type == Tok::KwLet) {
        return std::make_shared<Stmt::Let>(
            start_token,
            identifier,
            expr,
            has_var,
            anno
        );
    }
    else if (start_token->tok_type == Tok::KwStatic) {
        auto stmt = std::make_shared<Stmt::Static>(
            start_token,
            identifier,
            expr,
            has_var,
            anno
        );
        return stmt;
    }
    else {
        panic("Unexpected starting token.");
        return std::nullopt;
    }
}

std::optional<std::shared_ptr<Stmt>> Parser::field_statement() {
    auto start_token = previous();
    // Check for `var` or `mut`
    Binding::Mutability mutability = Binding::Mutability::None;
    if (match({Tok::KwVar})) {
        mutability = Binding::Mutability::Var;
    }
    else if (match({Tok::KwMut})) {
        mutability = Binding::Mutability::Mut;
    }

    // Get identifier
    if (!match({Tok::Identifier})) {
        Diagnostics::inst().emit_error(
            Err::NotAnIdentifier,
            "Expected identifier in field declaration.",
            previous()->location
        );
        return std::nullopt;
    }
    auto identifier = previous();

    if (match({Tok::ColonColon})) {
        Diagnostics::inst().emit_error(
            Err::DeclarationIdentWithColonColon,
            "Declaration identifier cannot contain `::`.",
            previous()->location
        );
        return std::nullopt;
    }

    // Get type annotation
    std::optional<std::shared_ptr<Annotation>> anno = std::nullopt;
    if (match({Tok::Colon})) {
        anno = annotation();
        if (!anno) {
            // At this point, an error has already been logged.
            return std::nullopt;
        }
    }
    else {
        Diagnostics::inst().emit_error(
            Err::FieldWithoutType,
            "Field declaration must have a type annotation.",
            peek()->location
        );
        return std::nullopt;
    }

    // Get optional default value
    std::optional<std::shared_ptr<Expr>> default_value = std::nullopt;
    if (match({Tok::Eq})) {
        default_value = expression();
        if (!default_value) {
            // At this point, an error has already been logged.
            return std::nullopt;
        }
    }

    return std::make_shared<Stmt::Field>(
        start_token,
        mutability,
        identifier,
        anno.value(),
        default_value
    );
}

std::optional<std::shared_ptr<Stmt>> Parser::func_statement() {
    auto start_token = previous();
    // Identifier
    if (!match({Tok::Identifier})) {
        Diagnostics::inst().emit_error(
            Err::NotAnIdentifier,
            "Expected identifier in declaration.",
            peek()->location
        );
        return std::nullopt;
    }
    auto identifier = previous();

    if (match({Tok::ColonColon})) {
        Diagnostics::inst().emit_error(
            Err::DeclarationIdentWithColonColon,
            "Declaration identifier cannot contain `::`.",
            previous()->location
        );
        return std::nullopt;
    }

    // Open parenthesis
    if (!match({Tok::LParen})) {
        Diagnostics::inst().emit_error(
            Err::FuncWithoutOpeningParen,
            "Expected `(` after function name.",
            peek()->location
        );
        return std::nullopt;
    }

    // Parameters
    std::vector<Stmt::Func::Param> parameters;
    bool is_variadic = false;
    do {
        // Closing parenthesis?
        if (peek()->tok_type == Tok::RParen) {
            // We allow trailing commas.
            break;
        }

        // Variadic parameter?
        if (match({Tok::DotDotDot})) {
            if (peek()->tok_type != Tok::RParen) {
                Diagnostics::inst().emit_error(
                    Err::UnexpectedTokenAfterVariadicParam,
                    "Expected closing `)` after variadic parameter.",
                    peek()->location
                );
                synchronize_elements();
                continue;
            }
            is_variadic = true;
            break;
        }

        // Has var?
        bool has_var = match({Tok::KwVar});
        // Parameter name
        if (!match({Tok::Identifier})) {
            Diagnostics::inst().emit_error(
                Err::NotAnIdentifier,
                "Expected identifier in function parameter.",
                peek()->location
            );
            synchronize_elements();
            continue;
        }
        auto param_name = previous();
        // Annotation (always required)
        if (!match({Tok::Colon})) {
            Diagnostics::inst().emit_error(
                Err::NotAType,
                "Expected type annotation in function parameter.",
                peek()->location
            );
            synchronize_elements();
            continue;
        }
        auto param_type = annotation();
        if (!param_type) {
            // At this point, an error has already been logged.
            synchronize_elements();
            continue;
        }
        // Optional default value
        std::optional<std::shared_ptr<Expr>> default_value = std::nullopt;
        if (match({Tok::Eq})) {
            default_value = expression();
            if (!default_value) {
                // At this point, an error has already been logged.
                synchronize_elements();
                continue;
            }
        }
        parameters.push_back(
            Stmt::Func::Param(has_var, param_name, *param_type, default_value)
        );
    } while (match({Tok::Comma}));

    // Closing parenthesis
    if (!match({Tok::RParen})) {
        Diagnostics::inst().emit_error(
            Err::UnexpectedToken,
            "Expected `)` after parsing parameters.",
            peek()->location
        );
        return std::nullopt;
    }

    // Return type (optional)
    std::optional<std::shared_ptr<Annotation>> return_type = std::nullopt;
    if (match({Tok::Arrow})) {
        return_type = annotation();
        if (!return_type) {
            // At this point, an error has already been logged.
            return std::nullopt;
        }
    }

    std::optional<std::shared_ptr<Expr::Block>> body_expr;
    // Function body
    if (match({Tok::DoubleArrow})) {
        // Single-expression function.
        // For simplicity, wrap it in a block.
        auto return_token =
            std::make_shared<Token>(Tok::KwReturn, previous()->location);
        auto expr_opt = expression();

        body_expr = std::make_shared<Expr::Block>(
            previous(),
            std::vector<std::shared_ptr<Stmt::IExecAllowed>>{
                std::make_shared<Stmt::Yield>(return_token, *expr_opt)
            },
            Expr::Block::Kind::Function,
            false
        );
    }
    else if (
        peek()->tok_type == Tok::Indent || peek()->tok_type == Tok::LBrace
    ) {
        // Block function
        auto block_expr = block(Expr::Block::Kind::Function);
        if (!block_expr) {
            // At this point, an error has already been logged.
            return std::nullopt;
        }
        body_expr = std::dynamic_pointer_cast<Expr::Block>(*block_expr);
    }
    else if (peek()->tok_type == Tok::Colon) {
        Diagnostics::inst().emit_error(
            Err::ColonInsteadOfIndent,
            "Unexpected `:` after `block` keyword.",
            peek()->location
        );
        Diagnostics::inst().emit_note(
            "Indentation is possibly ignored here. Consider using `{` for "
            "this "
            "block or using indentation for the surrounding scope."
        );
        return std::nullopt;
    }
    else {
        // No body provided. This is just a function header.
        body_expr = std::nullopt;
    }

    // Put it all together
    auto stmt = std::make_shared<Stmt::Func>(
        start_token,
        identifier,
        return_type,
        std::move(parameters),
        is_variadic,
        body_expr
    );
    return stmt;
}

std::optional<std::shared_ptr<Stmt>> Parser::module_statement() {
    std::shared_ptr<Token> start_token = previous();
    // Identifier
    if (!match({Tok::Identifier})) {
        Diagnostics::inst().emit_error(
            Err::NotAnIdentifier,
            "Expected identifier in module declaration.",
            peek()->location
        );
        return std::nullopt;
    }
    std::optional<std::shared_ptr<Name>> module_name = name();
    if (!module_name) {
        // At this point, an error has already been logged.
        return std::nullopt;
    }

    return std::make_shared<Stmt::Module>(start_token, *module_name);
}

std::optional<std::shared_ptr<Stmt>> Parser::namespace_statement() {
    auto start_token = previous();
    // Identifier
    if (!match({Tok::Identifier})) {
        Diagnostics::inst().emit_error(
            Err::NotAnIdentifier,
            "Expected identifier in namespace declaration.",
            peek()->location
        );
        return std::nullopt;
    }
    auto identifier = previous();

    if (match({Tok::ColonColon})) {
        Diagnostics::inst().emit_error(
            Err::DeclarationIdentWithColonColon,
            "Declaration identifier cannot contain `::`.",
            previous()->location
        );
        return std::nullopt;
    }

    Tok closing_token_type;
    if (match({Tok::Indent})) {
        closing_token_type = Tok::Dedent;
    }
    else if (match({Tok::LBrace})) {
        closing_token_type = Tok::RBrace;
    }
    else if (peek()->tok_type == Tok::Colon) {
        Diagnostics::inst().emit_error(
            Err::ColonInsteadOfIndent,
            "Unexpected `:` after namespace identifier.",
            peek()->location
        );
        Diagnostics::inst().emit_note(
            "Indentation is possibly ignored here. Consider using `{` for "
            "this "
            "block or using indentation for the surrounding scope."
        );
        return std::nullopt;
    }
    else {
        Diagnostics::inst().emit_error(
            Err::NamespaceWithoutBlock,
            "Expected indented block or `{` after namespace declaration.",
            peek()->location
        );
        return std::nullopt;
    }

    // Body
    std::vector<std::shared_ptr<Stmt::IDeclAllowed>> body_stmts;
    while (!match({closing_token_type})) {
        auto stmt = statement();
        if (!stmt) {
            synchronize_statements();
            continue;
        }
        auto decl_allowed_stmt =
            std::dynamic_pointer_cast<Stmt::IDeclAllowed>(*stmt);
        if (!decl_allowed_stmt) {
            Diagnostics::inst().emit_error(
                Err::NonDeclAllowedStmt,
                "Namespace does not allow this kind of statement.",
                stmt.value()->location
            );
            Diagnostics::inst().emit_note(
                "Only declaration-space statements are allowed directly "
                "inside "
                "a namespace. Execution-space statements must be in a "
                "local "
                "scope or at the top level."
            );
            if (PTR_INSTANCEOF(stmt.value(), Stmt::Let)) {
                Diagnostics::inst().emit_note(
                    "Variables declared with `let` are execution-space "
                    "statements. Consider using `static` instead of `let`."
                );
            }
            continue;
        }
        body_stmts.push_back(decl_allowed_stmt);
    }

    return std::make_shared<Stmt::Namespace>(
        start_token,
        identifier,
        std::move(body_stmts)
    );
}

std::optional<std::shared_ptr<Stmt>> Parser::extern_block_statement() {
    auto start_token = previous();

    // Optional ABI string
    auto abi = ABI::C;
    if (match({Tok::Str})) {
        auto abi_string = previous()->lexeme;
        if (abi_string == "\"C\"" || abi_string == "\"c\"") {
            abi = ABI::C;
        }
        else {
            Diagnostics::inst().emit_error(
                Err::ExternBlockUnrecognizedABI,
                "Unknown ABI specified in extern block declaration.",
                previous()->location
            );
            Diagnostics::inst().emit_note("Supported ABIs are: \"C\".");
        }
    }

    if (!match({Tok::Identifier})) {
        Diagnostics::inst().emit_error(
            Err::NotAnIdentifier,
            "Expected identifier after `extern`.",
            peek()->location
        );
        return std::nullopt;
    }
    if (match({Tok::ColonColon})) {
        Diagnostics::inst().emit_error(
            Err::DeclarationIdentWithColonColon,
            "Declaration identifier cannot contain `::`.",
            previous()->location
        );
        return std::nullopt;
    }
    auto identifier = previous();

    Tok closing_token_type;
    if (match({Tok::Indent})) {
        closing_token_type = Tok::Dedent;
    }
    else if (match({Tok::LBrace})) {
        closing_token_type = Tok::RBrace;
    }
    else if (peek()->tok_type == Tok::Colon) {
        Diagnostics::inst().emit_error(
            Err::ColonInsteadOfIndent,
            "Unexpected `:` after extern block identifier.",
            peek()->location
        );
        Diagnostics::inst().emit_note(
            "Indentation is possibly ignored here. Consider using `{` for "
            "this "
            "block or using indentation for the surrounding scope."
        );
        return std::nullopt;
    }
    else {
        Diagnostics::inst().emit_error(
            Err::ExternBlockWithoutBlock,
            "Expected indented block or `{` after extern block declaration.",
            peek()->location
        );
        return std::nullopt;
    }

    // Body
    std::vector<std::shared_ptr<Stmt::IDeclAllowed>> body_stmts;
    while (!match({closing_token_type})) {
        auto stmt_opt = statement();
        if (!stmt_opt) {
            synchronize_statements();
            continue;
        }
        auto stmt = stmt_opt.value();

        if (!PTR_INSTANCEOF(stmt, Stmt::Func) &&
            !PTR_INSTANCEOF(stmt, Stmt::Static)) {
            Diagnostics::inst().emit_error(
                Err::ExternBlockStmtNotVarOrFunc,
                "Expected function declaration or static variable "
                "declaration "
                "in extern block.",
                stmt->location
            );
            if (PTR_INSTANCEOF(stmt, Stmt::Let)) {
                Diagnostics::inst().emit_note(
                    "Variables declared with `let` are execution-space "
                    "statements. Consider using `static` instead of `let`."
                );
            }
            continue;
        }

        auto decl_allowed_stmt =
            std::dynamic_pointer_cast<Stmt::IDeclAllowed>(stmt);
        body_stmts.push_back(decl_allowed_stmt);
    }

    return std::make_shared<Stmt::ExternBlock>(
        start_token,
        identifier,
        std::move(body_stmts),
        abi
    );
}

std::optional<std::shared_ptr<Stmt>> Parser::typedef_statement() {
    auto typedef_token = previous();
    if (!match({Tok::Identifier})) {
        Diagnostics::inst().emit_error(
            Err::NotAnIdentifier,
            "Expected identifier after `typedef`.",
            peek()->location
        );
        return std::nullopt;
    }
    if (match({Tok::ColonColon})) {
        Diagnostics::inst().emit_error(
            Err::DeclarationIdentWithColonColon,
            "Declaration identifier cannot contain `::`.",
            previous()->location
        );
        return std::nullopt;
    }
    auto identifier = previous();
    if (!match({Tok::Eq})) {
        Diagnostics::inst().emit_error(
            Err::UnexpectedToken,
            "Expected `=` after typedef identifier.",
            peek()->location
        );
        return std::nullopt;
    }
    auto type_annotation = annotation();
    if (!type_annotation) {
        return std::nullopt;
    }
    return std::make_shared<Stmt::TypeDef>(
        typedef_token,
        identifier,
        *type_annotation
    );
}

std::optional<std::shared_ptr<Stmt>> Parser::struct_def_statement() {
    auto struct_token = previous();
    if (!match({Tok::Identifier})) {
        Diagnostics::inst().emit_error(
            Err::NotAnIdentifier,
            "Expected identifier after `struct`.",
            peek()->location
        );
    }
    if (match({Tok::ColonColon})) {
        Diagnostics::inst().emit_error(
            Err::DeclarationIdentWithColonColon,
            "Declaration identifier cannot contain `::`.",
            previous()->location
        );
        return std::nullopt;
    }
    auto identifier = previous();

    Tok closing_token_type;
    if (match({Tok::Indent})) {
        closing_token_type = Tok::Dedent;
    }
    else if (match({Tok::LBrace})) {
        closing_token_type = Tok::RBrace;
    }
    else if (peek()->tok_type == Tok::Colon) {
        Diagnostics::inst().emit_error(
            Err::ColonInsteadOfIndent,
            "Unexpected `:` after struct identifier.",
            peek()->location
        );
        Diagnostics::inst().emit_note(
            "Indentation is possibly ignored here. Consider using `{` for "
            "this "
            "block or using indentation for the surrounding scope."
        );
        return std::nullopt;
    }
    else {
        Diagnostics::inst().emit_error(
            Err::StructWithoutBlock,
            "Expected indented block or `{` after struct declaration.",
            peek()->location
        );
        return std::nullopt;
    }

    // Body
    std::vector<std::shared_ptr<Stmt::IStructAllowed>> body_stmts;
    while (!match({closing_token_type})) {
        auto stmt_opt = statement();
        if (!stmt_opt) {
            synchronize_statements();
            continue;
        }
        auto stmt = stmt_opt.value();

        if (!PTR_INSTANCEOF(stmt, Stmt::IStructAllowed)) {
            Diagnostics::inst().emit_error(
                Err::NonStructAllowedStmt,
                "Struct does not allow this kind of statement.",
                stmt->location
            );
            Diagnostics::inst().emit_note(
                "Only struct member declarations and declaration-space "
                "statements are allowed in struct definitions."
            );
            if (PTR_INSTANCEOF(stmt, Stmt::Let)) {
                Diagnostics::inst().emit_note(
                    "Variables declared with `let` are execution-space "
                    "statements. Consider using `static` instead of `let`."
                );
            }
            continue;
        }

        auto struct_allowed_stmt =
            std::dynamic_pointer_cast<Stmt::IStructAllowed>(stmt);
        body_stmts.push_back(struct_allowed_stmt);
    }

    return std::make_shared<Stmt::StructDef>(
        struct_token,
        identifier,
        std::move(body_stmts)
    );
}

std::optional<std::shared_ptr<Stmt>> Parser::print_statement() {
    auto print_token = previous();
    std::vector<std::shared_ptr<Expr>> expressions;

    do {
        auto expr = expression();
        if (!expr)
            return std::nullopt;
        expressions.push_back(*expr);
    } while (match({Tok::Comma}));

    return std::make_shared<Stmt::Print>(print_token, std::move(expressions));
}

std::optional<std::shared_ptr<Stmt>> Parser::dealloc_statement() {
    auto dealloc_token = previous();
    auto expr = expression();
    if (!expr) {
        return std::nullopt;
    }

    return std::make_shared<Stmt::Dealloc>(dealloc_token, *expr);
}

std::optional<std::shared_ptr<Stmt>> Parser::panic_statement() {
    auto panic_token = previous();
    std::vector<std::shared_ptr<Expr>> expressions;

    if (match({Tok::KwWith})) {
        do {
            auto expr = expression();
            if (!expr)
                return std::nullopt;
            expressions.push_back(*expr);
        } while (match({Tok::Comma}));
    }

    return std::make_shared<Stmt::Panic>(panic_token, std::move(expressions));
}

std::optional<std::shared_ptr<Stmt>> Parser::yield_statement() {
    auto yield_token = previous();
    auto expr = expression();
    if (!expr) {
        return std::nullopt;
    }

    return std::make_shared<Stmt::Yield>(yield_token, *expr);
}

std::optional<std::shared_ptr<Stmt>> Parser::expression_statement() {
    auto expr = expression();
    if (!expr)
        return std::nullopt;

    if (repl_mode && peek()->tok_type == Tok::Eof) {
        // If this is the last statement in REPL mode, we print the result.
        return std::make_shared<Stmt::Print>(*expr);
    }

    return std::make_shared<Stmt::Expression>(*expr);
}

std::optional<std::shared_ptr<Stmt>> Parser::statement() {
    // Consume semicolons to separate statements
    while (match({Tok::Semicolon}))
        ;

    std::optional<std::vector<Modifier>> modifiers = std::nullopt;
    std::optional<std::shared_ptr<Stmt>> stmt = std::nullopt;
    if (match({Tok::Hash})) {
        if (peek()->tok_type == Tok::LSquare) {
            modifiers = modifier_list();
        }
        else {
            Diagnostics::inst().emit_error(
                Err::UnexpectedTokenAfterHash,
                "Expected directive or modifier list after `#`.",
                previous()->location
            );
            return std::nullopt;
        }

        if (match({Tok::Semicolon})) {
            Diagnostics::inst().emit_error(
                Err::ModifierWithoutStatement,
                "Modifiers must be attached to a statement.",
                previous()->location
            );
            return std::nullopt;
        }
    }

    if (match({Tok::KwLet, Tok::KwStatic})) {
        stmt = variable_statement();
    }
    else if (match({Tok::KwField})) {
        stmt = field_statement();
    }
    else if (match({Tok::KwFunc})) {
        stmt = func_statement();
    }
    else if (match({Tok::KwModule})) {
        stmt = module_statement();
    }
    else if (match({Tok::KwNamespace})) {
        stmt = namespace_statement();
    }
    else if (match({Tok::KwExtern})) {
        stmt = extern_block_statement();
    }
    else if (match({Tok::KwTypedef})) {
        stmt = typedef_statement();
    }
    else if (match({Tok::KwStruct})) {
        stmt = struct_def_statement();
    }
    else if (match({Tok::Eof})) {
        if (modifiers.has_value()) {
            Diagnostics::inst().emit_error(
                Err::ModifierWithoutStatement,
                "Modifiers must be attached to a statement.",
                peek()->location
            );
        }
        stmt = std::make_shared<Stmt::Eof>(previous());
    }
    else if (match({Tok::KwPrintout})) {
        stmt = print_statement();
    }
    else if (match({Tok::KwPass})) {
        stmt = std::make_shared<Stmt::Pass>(previous());
    }
    else if (match({Tok::KwYield, Tok::KwBreak, Tok::KwReturn})) {
        stmt = yield_statement();
    }
    else if (match({Tok::KwContinue})) {
        stmt = std::make_shared<Stmt::Continue>(previous());
    }
    else if (match({Tok::KwDealloc})) {
        stmt = dealloc_statement();
    }
    else if (match({Tok::KwPanic})) {
        stmt = panic_statement();
    }
    else {
        stmt = expression_statement();
    }

    if (stmt.has_value() && modifiers.has_value()) {
        for (const auto& modifier : *modifiers) {
            bool result = stmt.value()->apply_modifier(modifier);
            if (!result) {
                Diagnostics::inst().emit_error(
                    Err::InvalidModifierForStatement,
                    "This modifier cannot be applied to this statement.",
                    modifier.location
                );
            }
        }
    }

    return stmt;
}

// MARK: Annotations

std::optional<std::shared_ptr<Annotation>> Parser::type_of_annotation() {
    auto typeof_token = previous();
    if (!match({Tok::LParen})) {
        Diagnostics::inst().emit_error(
            Err::TypeofWithoutOpeningParen,
            "Expected `(` after `typeof`.",
            peek()->location
        );
        return std::nullopt;
    }
    auto expr = expression();
    if (!match({Tok::RParen})) {
        Diagnostics::inst().emit_error(
            Err::UnexpectedToken,
            "Expected `)` after expression in "
            "typeof annotation.",
            peek()->location
        );
        return std::nullopt;
    }
    if (!expr) {
        // At this point, an error has already been logged.
        return std::nullopt;
    }

    return std::make_shared<Annotation::TypeOf>(typeof_token, *expr);
}

std::optional<std::shared_ptr<Annotation::NameRef>>
Parser::named_type_annotation() {
    auto name_opt = name();
    if (!name_opt)
        return std::nullopt;
    return std::make_shared<Annotation::NameRef>(name_opt.value());
}

std::optional<std::shared_ptr<Annotation::Tuple>> Parser::tuple_annotation() {
    // Tuple annotation
    auto lparen_token = previous();
    std::vector<std::shared_ptr<Annotation>> elements;
    do {
        if (peek()->tok_type == Tok::RParen) {
            // We allow trailing commas.
            break;
        }
        auto anno = annotation();
        if (!anno) {
            synchronize_elements();
        }
        else {
            elements.push_back(*anno);
        }
    } while (match({Tok::Comma}));

    if (!match({Tok::RParen})) {
        Diagnostics::inst().emit_error(
            Err::UnexpectedToken,
            "Expected `)` after expression in "
            "tuple annotation.",
            peek()->location
        );
        return std::nullopt;
    }

    return std::make_shared<Annotation::Tuple>(
        lparen_token,
        std::move(elements)
    );
}

std::optional<std::shared_ptr<Annotation::Array>> Parser::array_annotation() {
    // Array annotation
    auto lsquare_token = previous();
    if (match({Tok::RSquare})) {
        return std::make_shared<Annotation::Array>(lsquare_token);
    }
    auto element_anno = annotation();
    if (!element_anno)
        return std::nullopt;
    if (!match({Tok::Semicolon})) {
        Diagnostics::inst().emit_error(
            Err::UnexpectedToken,
            "Expected `;` after element type in array annotation.",
            peek()->location
        );
        return std::nullopt;
    }
    std::optional<size_t> arr_size = std::nullopt;
    if (match({Tok::Question})) {
        // Unsized array; do nothing.
    }
    else {
        arr_size = array_size();
        if (!arr_size)
            return std::nullopt;
    }
    if (!match({Tok::RSquare})) {
        Diagnostics::inst().emit_error(
            Err::UnexpectedToken,
            "Expected `]` after size in array annotation.",
            peek()->location
        );
        return std::nullopt;
    }
    return std::make_shared<Annotation::Array>(
        lsquare_token,
        *element_anno,
        arr_size
    );
}

std::optional<std::shared_ptr<Annotation::Object>> Parser::object_annotation() {
    // Object annotation
    auto lbrace_token = previous();
    std::vector<Annotation::Object::Field> fields;
    do {
        auto mutability = Binding::Mutability::None;
        if (peek()->tok_type == Tok::RBrace) {
            // We allow trailing commas.
            break;
        }
        if (match({Tok::KwMut})) {
            mutability = Binding::Mutability::Mut;
        }
        else if (match({Tok::KwVar})) {
            mutability = Binding::Mutability::Var;
        }

        if (!match({Tok::Identifier})) {
            Diagnostics::inst().emit_error(
                Err::NotAnIdentifier,
                "Expected identifier in object annotation field.",
                peek()->location
            );
            synchronize_elements();
            continue;
        }
        auto field_name_token = previous();
        if (!match({Tok::Colon})) {
            Diagnostics::inst().emit_error(
                Err::UnexpectedToken,
                "Expected `:` after field name in object annotation.",
                peek()->location
            );
            synchronize_elements();
            continue;
        }
        auto field_anno = annotation();
        if (!field_anno) {
            synchronize_elements();
            continue;
        }
        std::optional<std::shared_ptr<Expr>> default_value = std::nullopt;

        fields.push_back(
            Annotation::Object::Field(
                mutability,
                field_name_token,
                field_anno.value()
            )
        );
    } while (match({Tok::Comma}));

    if (!match({Tok::RBrace})) {
        Diagnostics::inst().emit_error(
            Err::UnexpectedToken,
            "Expected `}` after field in object annotation.",
            peek()->location
        );
        return std::nullopt;
    }
    return std::make_shared<Annotation::Object>(
        lbrace_token,
        std::move(fields)
    );
}

std::optional<std::shared_ptr<Annotation>> Parser::annotation() {
    // First, check for annotations that can have 'var': pointers and
    // references.
    bool has_var = false;
    if (match({Tok::KwVar}))
        has_var = true;

    if (match({Tok::At})) {
        auto at_token = previous();
        // Pointer annotation
        auto inner_anno = annotation();
        if (!inner_anno)
            return std::nullopt;
        return std::make_shared<Annotation::Pointer>(
            *inner_anno,
            at_token,
            has_var
        );
    }
    if (match({Tok::Amp})) {
        auto amp_token = previous();
        // Reference annotation
        auto inner_anno = annotation();
        if (!inner_anno)
            return std::nullopt;
        return std::make_shared<Annotation::Reference>(
            *inner_anno,
            amp_token,
            has_var
        );
    }

    if (has_var) {
        Diagnostics::inst().emit_error(
            Err::UnexpectedVarInAnnotation,
            "`var` is not allowed here. Use only with pointers or "
            "references.",
            previous()->location
        );
        return std::nullopt;
    }
    // Now check for other annotation types.

    if (match({Tok::KwTypeof})) {
        return type_of_annotation();
    }
    if (match({Tok::Identifier})) {
        return named_type_annotation();
    }
    if (match({Tok::Nullptr})) {
        return std::make_shared<Annotation::Nullptr>(previous());
    }
    if (match({Tok::Void})) {
        return std::make_shared<Annotation::Void>(previous());
    }
    if (match({Tok::LParen})) {
        return tuple_annotation();
    }
    if (match({Tok::LSquare})) {
        return array_annotation();
    }
    if (match({Tok::LBrace})) {
        return object_annotation();
    }
    Diagnostics::inst()
        .emit_error(Err::NotAType, "Not a valid type.", peek()->location);
    return std::nullopt;
}

// MARK: Interface

bool Parser::apply_context_modifier(
    std::shared_ptr<FrontendContext>& context, const Modifier& modifier
) {
    if (modifier.identifier == "start") {
        if (!modifier.args.empty()) {
            Diagnostics::inst().emit_error(
                Err::ModifierUnexpectedArguments,
                "The `start` modifier does not take any arguments.",
                modifier.location
            );
            return false;
        }
        context->is_start_module = true;
        return true;
    }
    else if (modifier.identifier == "module") {
        if (modifier.args.size() < 1 ||
            modifier.args[0]->tok_type != Tok::Identifier) {
            Diagnostics::inst().emit_error(
                Err::ModifierInvalidArguments,
                "The `module` modifier requires at least one identifier "
                "argument for the module name.",
                modifier.location
            );
            return false;
        }
        auto name = std::make_shared<Name>(modifier.args[0]);
        for (size_t i = 1; i < modifier.args.size(); i += 2) {
            if (modifier.args[i]->tok_type != Tok::ColonColon) {
                Diagnostics::inst().emit_error(
                    Err::ModifierInvalidArguments,
                    "The `module` modifier requires `::` between identifiers "
                    "in the module name.",
                    modifier.args[i]->location
                );
                return false;
            }
            if (i + 1 >= modifier.args.size() ||
                modifier.args[i + 1]->tok_type != Tok::Identifier) {
                Diagnostics::inst().emit_error(
                    Err::ModifierInvalidArguments,
                    "The `module` modifier requires an identifier after `::`.",
                    modifier.args[i]->location
                );
                return false;
            }
            name = std::make_shared<Name>(name, modifier.args[i + 1]);
        }
        // For now, do nothing with the module name. In the future, we will use
        // it to set the module name in the context.
        // TODO: Implement module name handling in the context.
        return true;
    }
    return false;
}

void Parser::run_parse(std::shared_ptr<FrontendContext>& context) {
    size_t start_size = context->stmts.size();

    while (!is_at_end()) {
        // Modifiers
        if (match({Tok::BangHash})) {
            if (peek()->tok_type != Tok::LSquare) {
                Diagnostics::inst().emit_error(
                    Err::UnexpectedTokenAfterHash,
                    "Expected directive or modifier list after `#`.",
                    previous()->location
                );
                synchronize_statements();
                continue;
            }
            std::optional<std::vector<Modifier>> modifiers = modifier_list();
            for (const auto& modifier : *modifiers) {
                bool result = apply_context_modifier(context, modifier);
                if (!result) {
                    Diagnostics::inst().emit_error(
                        Err::InvalidModifierForContext,
                        "This modifier cannot be applied to the context.",
                        modifier.location
                    );
                }
            }
            continue;
        }
        // Statements
        auto stmt = statement();
        if (!stmt.has_value()) {
            synchronize_statements();
            continue;
        }
        else if (PTR_INSTANCEOF(stmt.value(), Stmt::Module)) {
            // Module statements get special treatment.
            if (repl_mode) {
                Diagnostics::inst().emit_error(
                    Err::ModuleStatementInREPL,
                    "Module statements are not allowed in REPL mode.",
                    stmt.value()->location
                );
                continue;
            }
            if (context->custom_module_name.has_value()) {
                Diagnostics::inst().emit_error(
                    Err::MultipleModuleStatements,
                    "Module statement already present in this compilation "
                    "unit.",
                    stmt.value()->location
                );
                Diagnostics::inst().emit_note(
                    "Previous module statement here.",
                    context->custom_module_name.value()->identifier->location
                );
            }
            else {
                std::shared_ptr<Stmt::Module> module_stmt =
                    std::dynamic_pointer_cast<Stmt::Module>(stmt.value());
                context->custom_module_name = module_stmt->name;
            }
            continue;
        }
        else if (!PTR_INSTANCEOF(stmt.value(), Stmt::ITopLevel)) {
            Diagnostics::inst().emit_error(
                Err::NonTopLevelAllowedStmt,
                "Top level does not allow this kind of statement.",
                stmt.value()->location
            );
            continue;
        }
        else if (repl_mode && incomplete_statement) {
            context->status = Status::WaitingForInput;
            // Roll back any statements added during this parse.
            context->stmts.resize(start_size);
            return;
        }
        context->stmts.push_back(*stmt);
    }

    if (Diagnostics::inst().get_errors().empty()) {
        context->status = Status::OK;
    }
    else if (repl_mode) {
        context->status = Status::ErrorRecoverable;
        // Roll back any statements added during this parse.
        context->stmts.resize(start_size);
    }
    else {
        context->status = Status::ErrorFatal;
        // Roll back any statements added during this parse.
        context->stmts.resize(start_size);
    }
}

void Parser::parse(std::shared_ptr<FrontendContext>& context) {
    if (context->status != Status::OK) {
        panic("Context is in an error state.");
    }

    Parser parser(
        std::move(context->scanned_tokens),
        context->compile_mode == CompileMode::REPL
    );
    context->scanned_tokens = {};
    parser.run_parse(context);
}

} // namespace nico
