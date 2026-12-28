#include "nico_core/frontend/components/lexer.h"

#include <charconv>
#include <string>

#include "nico_core/shared/compile_mode.h"
#include "nico_core/shared/diagnostics.h"
#include "nico_core/shared/error_code.h"
#include "nico_core/shared/status.h"
#include "nico_core/shared/utils.h"

namespace nico {

std::unordered_map<std::string_view, Tok> Lexer::keywords = {
    // Literals

    {"inf", Tok::FloatDefault},
    {"inf32", Tok::Float32},
    {"inf64", Tok::Float64},
    {"nan", Tok::FloatDefault},
    {"nan32", Tok::Float32},
    {"nan64", Tok::Float64},
    {"true", Tok::Bool},
    {"false", Tok::Bool},
    {"nullptr", Tok::Nullptr},
    {"void", Tok::Void},

    // Keywords

    {"let", Tok::KwLet},
    {"static", Tok::KwStatic},
    {"field", Tok::KwField},
    {"func", Tok::KwFunc},
    {"module", Tok::KwModule},
    {"namespace", Tok::KwNamespace},
    {"extern", Tok::KwExtern},
    {"struct", Tok::KwStruct},
    {"typedef", Tok::KwTypedef},

    {"break", Tok::KwBreak},
    {"continue", Tok::KwContinue},
    {"return", Tok::KwReturn},
    {"yield", Tok::KwYield},
    {"pass", Tok::KwPass},

    {"dealloc", Tok::KwDealloc},
    {"printout", Tok::KwPrintout},
    {"panic", Tok::KwPanic},

    {"var", Tok::KwVar},
    {"mut", Tok::KwMut},

    {"and", Tok::KwAnd},
    {"or", Tok::KwOr},
    {"not", Tok::KwNot},
    {"block", Tok::KwBlock},
    {"unsafe", Tok::KwUnsafe},
    {"if", Tok::KwIf},
    {"then", Tok::KwThen},
    {"else", Tok::KwElse},
    {"loop", Tok::KwLoop},
    {"while", Tok::KwWhile},
    {"do", Tok::KwDo},
    {"for", Tok::KwFor},
    {"of", Tok::KwOf},
    {"with", Tok::KwWith},

    {"as", Tok::KwAs},
    {"is", Tok::KwIs},
    {"sizeof", Tok::KwSizeof},
    {"typeof", Tok::KwTypeof},
    {"transmute", Tok::KwTransmute},
    {"alloc", Tok::KwAlloc},
    {"new", Tok::KwNew}
};

std::unordered_set<std::string_view> Lexer::reserved_words = {
    "import",
    "public",
    "private",
    "using",
    "from",
    "async",
    "await",
    "prop",
    "overloadedfn"
};

bool Lexer::is_at_end() const {
    return current >= file->src_code.length();
}

std::shared_ptr<Token> Lexer::make_token(Tok tok_type, std::any literal) const {
    Location location(file, start, current - start, line);
    return std::make_shared<Token>(tok_type, location, literal);
}

void Lexer::add_token(Tok tok_type, std::any literal) {
    tokens.push_back(make_token(tok_type, literal));
}

char Lexer::peek(int lookahead) const {
    return current + lookahead < file->src_code.length()
               ? file->src_code[current + lookahead]
               : '\0';
}

char Lexer::advance() {
    if (is_at_end())
        return '\0';
    current++;
    char c = file->src_code[current - 1];
    return c;
}

bool Lexer::match(char expected) {
    if (is_at_end())
        return false;
    if (file->src_code[current] != expected)
        return false;
    current++;
    return true;
}

bool Lexer::match_all(std::string_view expected) {
    if (current + expected.length() > file->src_code.length()) {
        return false;
    }
    for (size_t i = 0; i < expected.length(); i++) {
        if (file->src_code[current + i] != expected[i]) {
            return false;
        }
    }
    current += expected.length();
    return true;
}

bool Lexer::is_whitespace(char c) const {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

bool Lexer::is_digit(char c, int base, bool allow_underscore) const {
    if (allow_underscore && c == '_') {
        return true;
    }
    switch (base) {
    case 2:
        return c == '0' || c == '1';
    case 8:
        return c >= '0' && c <= '7';
    case 10:
        return c >= '0' && c <= '9';
    case 16:
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
               (c >= 'A' && c <= 'F');
    default:
        panic("Invalid base: " + std::to_string(base));
    }
}

bool Lexer::is_alpha(char c) const {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

bool Lexer::is_alpha_numeric(char c) const {
    return is_alpha(c) || is_digit(c);
}

void Lexer::consume_whitespace() {
    // Go back to the previous character.
    current--;

    unsigned current_spaces = 0;
    unsigned current_tabs = 0;

    // Here, we handle a unique edge case.
    // In most cases, we initialize `is_left_spacing` to false, and only set it
    // to true once we reach a newline character.
    // We set it to false because this function is almost never called at the
    // start of a line (only in the middle or at the end of a line).
    // The lone exception is when the first character of input is whitespace.
    // In this case, we want to treat the whitespace as left spacing.
    bool is_left_spacing = current == 0;

    // Consume all whitespace.
    while (true) {
        char c = peek();
        if (c == ' ') {
            current_spaces++;
        }
        else if (c == '\t') {
            current_tabs++;
        }
        else if (c == '\r') {
            // Ignore.
        }
        else if (c == '\n') {
            current_spaces = 0;
            current_tabs = 0;
            is_left_spacing = true;
            line++;
            start = current + 1;
        }
        else {
            break;
        }
        advance();
        // If a line contains only whitespace characters, that line is
        // effectively ignored.
    }

    // If within grouping tokens or not on a newline...
    if (!grouping_token_stack.empty() || !is_left_spacing) {
        // This spacing is not left spacing.
        // Return early.
        return;
    }
    // Otherwise, the current spacing is left spacing.

    // If user tried to mix left spacing...
    if (current_spaces > 0 && current_tabs > 0) {
        auto token = make_token(Tok::Unknown);
        Diagnostics::inst().emit_error(
            Err::MixedLeftSpacing,
            "Line left spacing contains both tabs and spaces.",
            token->location
        );
        return;
    }
    else if (current_spaces && left_spacing_type == '\t') {
        auto token = make_token(Tok::Unknown);
        Diagnostics::inst().emit_error(
            Err::InconsistentLeftSpacing,
            "Left spacing uses spaces when previous lines used tabs.",
            token->location
        );
        return;
    }
    else if (current_tabs && left_spacing_type == ' ') {
        auto token = make_token(Tok::Unknown);
        Diagnostics::inst().emit_error(
            Err::InconsistentLeftSpacing,
            "Left spacing uses tabs when previous lines used spaces.",
            token->location
        );
        return;
    }

    // Set curr_line_left_spacing to whichever isn't 0.
    unsigned curr_line_left_spacing = current_spaces | current_tabs;

    // Update left_spacing_type.
    if (curr_line_left_spacing == 0) {
        left_spacing_type = '\0';
    }
    else {
        left_spacing_type = current_spaces ? ' ' : '\t';
    }

    // Handle indents.
    if (!tokens.empty() && tokens.back()->tok_type == Tok::Colon) {
        // If the last token was a colon...
        if (curr_line_left_spacing <= prev_line_left_spacing) {
            // If the current left spacing is not greater than the previous
            // line's spacing, log an error.
            Diagnostics::inst().emit_error(
                Err::MalformedIndent,
                "Expected indent with left-spacing greater than " +
                    std::to_string(prev_line_left_spacing) + ".",
                tokens.back()->location
            );
            Diagnostics::inst().emit_note(
                "Next line only has left-spacing of " +
                    std::to_string(curr_line_left_spacing) +
                    ". If this is meant to be an empty block, add a `pass` "
                    "statement.",
                make_token(Tok::Unknown)->location
            );
        }
        // Change the colon token to an indent token.
        tokens.back()->tok_type = Tok::Indent;
        left_spacing_stack.push_back(prev_line_left_spacing);
    }

    // Handle dedents.
    while (!left_spacing_stack.empty() &&
           curr_line_left_spacing <= left_spacing_stack.back()) {
        left_spacing_stack.pop_back();
        add_token(Tok::Dedent);
    }

    prev_line_left_spacing = curr_line_left_spacing;
}

void Lexer::identifier() {
    while (is_alpha_numeric(peek())) {
        advance();
    }
    auto token = make_token(Tok::Identifier);
    std::string_view text = token->lexeme;

    if (auto it = keywords.find(text); it != keywords.end()) {
        token->tok_type = it->second;
    }
    else if (reserved_words.find(text) != reserved_words.end()) {
        Diagnostics::inst().emit_error(
            Err::WordIsReserved,
            "'" + std::string(token->lexeme) +
                "' is a reserved word and cannot be used as an identifier.",
            token->location
        );
    }

    tokens.push_back(token);
}

void Lexer::tuple_index() {
    current--;
    std::string numeric_string;
    while (is_digit(peek())) {
        numeric_string += advance();
    }
    size_t num = 0;

    auto result = std::from_chars(
        numeric_string.data(),
        numeric_string.data() + numeric_string.size(),
        num
    );

    if (result.ec == std::errc::result_out_of_range) {
        Diagnostics::inst().emit_error(
            Err::TupleIndexOutOfRange,
            "Tuple index is too large.",
            make_token(Tok::Unknown)->location
        );
        return;
    }
    else if (result.ec != std::errc()) {
        panic(
            "Lexer::tuple_index: Failed to parse \"" + numeric_string +
            "\" as a size_t: " + std::make_error_code(result.ec).message()
        );
    }

    add_token(Tok::TupleIndex, num);
}

void Lexer::numeric_literal() {
    current--;
    uint8_t base = 10;
    bool has_dot = false;
    bool has_exp = false;
    bool has_digit = false;

    if (match_all("0b")) {
        base = 2;
    }
    else if (match_all("0o")) {
        base = 8;
    }
    else if (match_all("0x")) {
        base = 16;
    }

    while (is_digit(peek(), base, true)) {
        if (peek() == '_') {
            advance();
            continue;
        }
        advance();
        has_digit = true;

        if (peek() == '.') {
            advance();
            // A dot can only appear once, before any exponent, only in base 10,
            // and only if the next character is a digit.
            if (has_dot || has_exp || base != 10 || !is_digit(peek())) {
                auto prev_start = start;
                start = current - 1;
                Diagnostics::inst().emit_error(
                    Err::UnexpectedDotInNumber,
                    "Unexpected '.' in number.",
                    make_token(Tok::Unknown)->location
                );
                start = prev_start;
                return;
            }
            has_dot = true;
        }

        if (base != 16 && (peek() == 'e' || peek() == 'E')) {
            // numeric_string += advance();
            advance();
            // If the next character is a '+' or '-', advance.
            if (peek() == '+' || peek() == '-') {
                // numeric_string += advance();
                advance();
            }
            // An exponent can only appear once, only in base 10, and only if
            // the next character is a digit.
            if (has_exp || base != 10 || !is_digit(peek())) {
                auto prev_start = start;
                start = current - 1;
                Diagnostics::inst().emit_error(
                    Err::UnexpectedExpInNumber,
                    "Unexpected exponent in number.",
                    make_token(Tok::Unknown)->location
                );
                start = prev_start;
                return;
            }
            has_exp = true;
        }
    }
    if (!has_digit) {
        // This can only happen if the first part of the number is a base
        // prefix.
        auto prev_start = start;
        start = current;
        Diagnostics::inst().emit_error(
            Err::UnexpectedEndOfNumber,
            "Expected base " + std::to_string(base) + " digit.",
            make_token(Tok::Unknown)->location
        );
        start = prev_start;
        return;
    }

    add_token(Tok::Unknown);

    // Handle type suffixes.
    auto token = tokens.back();
    if (match_all("i8")) {
        token->tok_type = Tok::Int8;
    }
    else if (match_all("i16")) {
        token->tok_type = Tok::Int16;
    }
    else if (match_all("i32")) {
        token->tok_type = Tok::Int32;
    }
    else if (match_all("i64")) {
        token->tok_type = Tok::Int64;
    }
    else if (match_all("u8")) {
        token->tok_type = Tok::UInt8;
    }
    else if (match_all("u16")) {
        token->tok_type = Tok::UInt16;
    }
    else if (match_all("u32")) {
        token->tok_type = Tok::UInt32;
    }
    else if (match_all("u64")) {
        token->tok_type = Tok::UInt64;
    }
    else if (match_all("f32")) {
        token->tok_type = Tok::Float32;
    }
    else if (match_all("f64")) {
        token->tok_type = Tok::Float64;
    }
    else if (match('l') || match('L')) {
        token->tok_type = Tok::Int64;
    }
    else if (match_all("ul") || match_all("UL")) {
        token->tok_type = Tok::UInt64;
    }
    else if (match('u') || match('U')) {
        token->tok_type = Tok::UInt32;
    }
    else if (match('f') || match('F')) {
        token->tok_type = Tok::Float32;
    }
    else {
        if (has_dot || has_exp) {
            token->tok_type = Tok::FloatDefault;
        }
        else {
            token->tok_type = Tok::IntDefault;
        }
    }

    if (is_digit(peek(), 16)) {
        auto prev_start = start;
        start = current;
        Diagnostics::inst().emit_error(
            Err::DigitInWrongBase,
            "Digit not allowed in numbers of base " + std::to_string(base) +
                ".",
            make_token(Tok::Unknown)->location
        );
        start = prev_start;
    }
    else if (is_alpha(peek())) {
        auto prev_start = start;
        start = current;
        Diagnostics::inst().emit_error(
            Err::InvalidCharAfterNumber,
            "Number cannot be followed by an alphabetic character.",
            make_token(Tok::Unknown)->location
        );
        Diagnostics::inst().emit_note("Consider adding a space here.");
        start = prev_start;
    }
}

void Lexer::str_literal() {
    std::string str_content;
    while (peek() != '"' && !is_at_end()) {
        // A normal str literal cannot span multiple lines
        if (peek() == '\n') {
            Diagnostics::inst().emit_error(
                Err::UnterminatedStr,
                "Unterminated string.",
                make_token(Tok::Unknown)->location
            );
            add_token(Tok::Str);
            return;
        }

        // Handle escape sequences.
        if (peek() == '\\') {
            advance();
            switch (advance()) {
            case 'n':
                str_content += '\n';
                break;
            case 'r':
                str_content += '\r';
                break;
            case 't':
                str_content += '\t';
                break;
            case 'b':
                str_content += '\b';
                break;
            case 'f':
                str_content += '\f';
                break;
            case '0':
                str_content += '\0';
                break;
            case '\\':
                str_content += '\\';
                break;
            case '"':
                str_content += '"';
                break;
            case '\'':
                str_content += '\'';
                break;
            case '%':
                str_content += '%';
                break;
            case '{':
                str_content += '{';
                break;
            default: {
                auto prev_start = start;
                start = current - 1;
                Diagnostics::inst().emit_error(
                    Err::InvalidEscSeq,
                    "Invalid escape sequence.",
                    make_token(Tok::Unknown)->location
                );
                start = prev_start;
            }
            }
        }
        else {
            str_content += advance();
        }
    }

    if (is_at_end()) {
        Diagnostics::inst().emit_error(
            Err::UnterminatedStr,
            "Unterminated string.",
            make_token(Tok::Unknown)->location
        );
        return;
    }

    advance(); // Consume the closing quote.

    add_token(Tok::Str, str_content);
}

void Lexer::multi_line_comment() {
    unsigned open_count = 1;
    auto opening_token = make_token(Tok::SlashStar);
    while (open_count) {
        if (is_at_end()) {
            // If in REPL mode, request more input instead of erroring.
            if (repl_mode) {
                unclosed_comment = true;
                return;
            }

            Diagnostics::inst().emit_error(
                Err::UnclosedComment,
                "Unclosed multi-line comment.",
                opening_token->location
            );

            auto prev_start = start;
            start = current;
            std::string msg = "Consider adding `";
            for (unsigned i = 0; i < open_count; i++)
                msg += "*/";
            msg += "` here.";
            Diagnostics::inst().emit_note(
                msg,
                make_token(Tok::Unknown)->location
            );
            start = prev_start;
            return;
        }

        if (peek() == '/' && peek(1) == '*') {
            open_count++;
            advance();
        }
        else if (peek() == '*' && peek(1) == '/') {
            open_count--;
            advance();
        }

        if (peek() == '\n') {
            line++;
        }

        advance();
    }
}

void Lexer::scan_token() {
    char c = advance();
    switch (c) {
    case ' ':
    case '\t':
    case '\r':
    case '\n':
        consume_whitespace();
        break;
    case '(':
        add_token(Tok::LParen);
        grouping_token_stack.push_back(')');
        break;
    case '{':
        add_token(Tok::LBrace);
        grouping_token_stack.push_back('}');
        break;
    case '[':
        add_token(Tok::LSquare);
        grouping_token_stack.push_back(']');
        break;
    case ')': {
        auto t = make_token(Tok::RParen);
        if (grouping_token_stack.empty()) {
            Diagnostics::inst().emit_error(
                Err::ClosingUnopenedGrouping,
                "Found ')' without '('.",
                t->location
            );
        }
        else if (grouping_token_stack.back() != c) {
            Diagnostics::inst().emit_error(
                Err::UnclosedGrouping,
                "Expected '" + std::string(1, grouping_token_stack.back()) +
                    "' before ')'.",
                t->location
            );
        }
        else {
            grouping_token_stack.pop_back();
            tokens.push_back(t);
        }
        break;
    }
    case '}': {
        auto t = make_token(Tok::RBrace);
        if (grouping_token_stack.empty()) {
            Diagnostics::inst().emit_error(
                Err::ClosingUnopenedGrouping,
                "Found '}' without '{'.",
                t->location
            );
        }
        else if (grouping_token_stack.back() != c) {
            Diagnostics::inst().emit_error(
                Err::UnclosedGrouping,
                "Expected '" + std::string(1, grouping_token_stack.back()) +
                    "' before '}'.",
                t->location
            );
        }
        else {
            grouping_token_stack.pop_back();
            tokens.push_back(t);
        }
        break;
    }
    case ']': {
        auto t = make_token(Tok::RSquare);
        if (grouping_token_stack.empty()) {
            Diagnostics::inst().emit_error(
                Err::ClosingUnopenedGrouping,
                "Found ']' without '['.",
                t->location
            );
        }
        else if (grouping_token_stack.back() != c) {
            Diagnostics::inst().emit_error(
                Err::UnclosedGrouping,
                "Expected '" + std::string(1, grouping_token_stack.back()) +
                    "' before ']'.",
                t->location
            );
        }
        else {
            grouping_token_stack.pop_back();
            tokens.push_back(t);
        }
        break;
    }
    case ',':
        add_token(Tok::Comma);
        break;
    case ';':
        add_token(Tok::Semicolon);
        break;
    case '@':
        add_token(Tok::At);
        break;
    case '&':
        add_token(Tok::Amp);
        break;
    case '^':
        add_token(Tok::Caret);
        break;
    case ':':
        add_token(match(':') ? Tok::ColonColon : Tok::Colon);
        break;
    case '+':
        add_token(match('=') ? Tok::PlusEq : Tok::Plus);
        break;
    case '-':
        if (match('='))
            add_token(Tok::MinusEq);
        else if (match('>'))
            add_token(Tok::Arrow);
        else
            add_token(Tok::Minus);
        break;
    case '*':
        if (match('='))
            add_token(Tok::StarEq);
        else if (match('/'))
            Diagnostics::inst().emit_error(
                Err::ClosingUnopenedComment,
                "Found '*/' without '/*'.",
                make_token(Tok::Unknown)->location
            );
        else
            add_token(Tok::Star);
        break;
    case '/':
        if (match('='))
            add_token(Tok::SlashEq);
        else if (match('/'))
            // Single-line comment.
            while (peek() != '\n' && !is_at_end())
                advance();
        else if (match('*'))
            // Multi-line comment.
            multi_line_comment();
        else
            add_token(Tok::Slash);
        break;
    case '%':
        add_token(match('=') ? Tok::PercentEq : Tok::Percent);
        break;
    case '|':
        add_token(match('=') ? Tok::BarEq : Tok::Bar);
        break;
    case '!':
        if (match('=')) {
            add_token(Tok::BangEq);
        }
        else if (match('#')) {
            add_token(Tok::BangHash);
        }
        else {
            add_token(Tok::Bang);
        }
        break;
    case '=':
        if (match('='))
            add_token(Tok::EqEq);
        else if (match('>'))
            add_token(Tok::DoubleArrow);
        else
            add_token(Tok::Eq);
        break;
    case '>':
        add_token(match('=') ? Tok::GtEq : Tok::Gt);
        break;
    case '<':
        add_token(match('=') ? Tok::LtEq : Tok::Lt);
        break;
    case '.':
        add_token(
            match('.') ? match('.') ? Tok::DotDotDot : Tok::DotDot : Tok::Dot
        );
        break;
    case '?':
        add_token(Tok::Question);
        break;
    case '#':
        add_token(Tok::Hash);
        break;
    case '"':
        str_literal();
        break;
    default:
        if (is_alpha(c)) {
            identifier();
        }
        else if (is_digit(c)) {
            if (tokens.size() > 0 && tokens.back()->tok_type == Tok::Dot)
                // If the previous token was a dot, scan as a tuple index.
                tuple_index();
            else
                numeric_literal();
        }
        else {
            auto token = make_token(Tok::Unknown);
            Diagnostics::inst().emit_error(
                Err::UnexpectedChar,
                "Unexpected character.",
                token->location
            );
        }
    }
}

void Lexer::run_scan(std::shared_ptr<FrontendContext>& context) {
    while (!is_at_end()) {
        start = current;
        scan_token();
    }

    if (repl_mode) {
        // If in REPL mode, and we need more input, pause.
        if (unclosed_comment || !grouping_token_stack.empty() ||
            !left_spacing_stack.empty() ||
            (!tokens.empty() && tokens.back()->tok_type == Tok::Colon)) {
            context->status = Status::WaitingForInput;
            return;
        }
    }

    auto eof_token = make_token(Tok::Eof);

    if (!grouping_token_stack.empty()) {
        Diagnostics::inst().emit_error(
            Err::UnclosedGrouping,
            "Expected '" + std::string(1, grouping_token_stack.back()) +
                "' before end of file.",
            eof_token->location
        );
    }

    while (!left_spacing_stack.empty()) {
        left_spacing_stack.pop_back();
        add_token(Tok::Dedent);
    }

    tokens.push_back(eof_token);

    if (Diagnostics::inst().get_errors().empty()) {
        context->status = Status::OK;
        context->scanned_tokens = std::move(tokens);
    }
    else if (repl_mode) {
        context->status = Status::ErrorRecoverable;
    }
    else {
        context->status = Status::ErrorFatal;
    }
}

void Lexer::scan(std::shared_ptr<FrontendContext>& context) {
    if (context->status != Status::OK) {
        panic("Context is in an error state.");
    }

    Lexer lexer(context->file, context->compile_mode == CompileMode::REPL);
    lexer.run_scan(context);
}

} // namespace nico
