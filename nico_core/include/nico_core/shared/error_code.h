#ifndef NICO_CORE_ERROR_CODE_H
#define NICO_CORE_ERROR_CODE_H

namespace nico {

/**
 * @brief An error code that can be issued by the compiler.
 *
 * Error codes are named based on what the compiler *observes*, not what is
 * disallowed.
 */
enum class Err {
    // Null error; may be issued if there is no error.
    Null = 0,
    // Default error; should never be issued under normal circumstances.
    Default,

    // Configuration error
    ConfigError = 1000,
    // The compiler cannot lookup the target for code generation.
    CannotLookupTarget,
    // The compiler cannot create a target machine for code generation.
    CannotCreateTargetMachine,

    // Lexer error
    LexerError = 2000,
    // An unexpected character was found in the source code.
    UnexpectedChar,
    // A closing grouping token was found without a matching opening token.
    UnclosedGrouping,
    // A grouping token was found to close without an opening token.
    ClosingUnopenedGrouping,
    // A multi-line comment was not closed at the end of the file.
    UnclosedComment,
    // A token was found to close a multi-line comment without an opening token.
    ClosingUnopenedComment,
    // A line was found with left spacing consisting of both tabs and spaces.
    MixedLeftSpacing,
    // A line was found with left spacing that is inconsistent with previous
    // lines.
    InconsistentLeftSpacing,
    // An indent was detected with an improper number of spaces.
    MalformedIndent,
    // An attempt was made a tuple index that is out of range.
    TupleIndexOutOfRange,
    // An unexpected dot was found in a numeric literal.
    UnexpectedDotInNumber,
    // An unexpected exponent was found in a numeric literal.
    UnexpectedExpInNumber,
    // A digit was found in a number that did not allow digits of this base.
    DigitInWrongBase,
    // The end of a number literal was reached unexpectedly.
    UnexpectedEndOfNumber,
    // A number token is followed by an alphanumeric character.
    InvalidCharAfterNumber,
    // A string literal was not closed at the end of the line or file.
    UnterminatedStr,
    // An escape sequence was found that is not valid.
    InvalidEscSeq,
    // An identifier was found that matches a reserved word.
    WordIsReserved,

    // Parser error
    ParserError = 3000,
    // An expression was expected but not found.
    NotAnExpression,
    // A statement was found where an identifier was expected but not found.
    NotAnIdentifier,
    // An identifier-like tokenwas expected for a modifier, but not found.
    NotAModifier,
    // A declaration identifier was found with a `::` in it.
    DeclarationIdentWithColonColon,
    // A non-execution-space statement was found in a region that only allows
    // execution-space statements.
    NonExecAllowedStmt,
    // A non-declaration-space statement was found in a region that only allows
    // declaration-space statements.
    NonDeclAllowedStmt,
    // A non-struct-allowed statement was found in a struct definition.
    NonStructAllowedStmt,
    // A non-top-level statement was found at the top level.
    NonTopLevelAllowedStmt,
    // An extern block statement was neither a variable nor a function.
    ExternBlockStmtNotVarOrFunc,
    // A compile-time constant expression was expected but not found.
    NonCompileTimeExpr,
    // A numeric literal could not be parsed due to being out of range for the
    // expected type.
    NumberOutOfRange,
    // A natural number literal was found without an IntDefault token.
    NaturalNumberWithoutIntDefaultToken,
    // A natural number literal could not be parsed due to being out of
    // range.
    ArraySizeTooLarge,
    // An alphabetic character was found in a natural number literal.
    AlphaCharInArraySize,
    // A negative sign was found before an unsigned integer literal.
    NegativeOnUnsignedLiteral,
    // A type was expected but not found.
    NotAType,
    // A named type was expected but not found.
    NotANamedType,
    // An unexpected token was found where specific token was expected.
    UnexpectedToken,
    // A let statement was found without a type or value.
    VariableWithoutTypeOrValue,
    // A field statement was found without a type annotation.
    FieldWithoutType,
    // A typeof annotation was found without an opening parenthesis.
    TypeofWithoutOpeningParen,
    // A function statement was found without an opening parenthesis.
    FuncWithoutOpeningParen,
    // A variadic parameter was not followed by a closing parenthesis.
    UnexpectedTokenAfterVariadicParam,
    // A closing parenthesis was found without a matching opening parenthesis.
    UnexpectedClosingParen,
    // A block keyword was found without a proper opening token.
    NotABlock,
    // A colon was found where an indent is normally expected to start a block.
    ColonInsteadOfIndent,
    // A dot was not followed by an identifier or integer.
    UnexpectedTokenAfterDot,
    // An `alloc for` expression was found without an `of` keyword.
    AllocForWithoutOf,
    // A conditional expression was found without a `then` keyword or block.
    ConditionalWithoutThenOrBlock,
    // A while-loop expression was found without a `do` keyword or block.
    WhileLoopWithoutDoOrBlock,
    // A do-while loop was found without a `while` keyword.
    DoWhileLoopWithoutWhile,
    // A namespace declaration was found without a block.
    NamespaceWithoutBlock,
    // An extern block declaration was found without a block.
    ExternBlockWithoutBlock,
    // A struct definition was found without a block.
    StructWithoutBlock,
    // A `var` keyword was found without an address-of operator.
    UnexpectedVarInExpression,
    // A variable annotation contained an unexpected `var` keyword.
    UnexpectedVarInAnnotation,
    // A positional argument was found after a named argument.
    PosArgumentAfterNamedArgument,
    // An extern block declaration was found with an unrecognized ABI string.
    ExternBlockUnrecognizedABI,
    // A module statement was found after one had already been parsed previously
    // in the file.
    MultipleModuleStatements,
    // A module statement was found in REPL mode.
    ModuleStatementInREPL,
    // A `#` token was found followed by an unexpected token.
    UnexpectedTokenAfterHash,
    // A modifier was found without a statement to modify.
    ModifierWithoutStatement,
    // A modifier was found that cannot be applied to the following statement.
    InvalidModifierForStatement,
    // A context modifier was found that cannot be applied to the current
    // context.
    InvalidModifierForContext,
    // A modifier was found that does not require any arguments but was given
    // some.
    ModifierUnexpectedArguments,
    // A modifier was found that requires arguments but was not given any.
    ModifierExpectedArguments,
    // A modifier was found with an invalid set of arguments.
    ModifierInvalidArguments,
    // A modifier was found that affects a property that has already been set by
    // a previous modifier.
    ModifierAlreadyApplied,

    // Parser warning
    ParserWarning = 3500,
    // A loop condition was found with the literal `true` as its condition.
    LoopWithTrueCondition,

    // Global type check error
    GlobalTypeError = 4000,
    // An immutable variable was declared without an initializer.
    ImmutableWithoutInitializer,
    // An attempt was made to declare an extern block within another extern
    // block.
    ExternBlockInExternBlock,
    // An attempt was made to declare a namespace within an extern block.
    NamespaceInExternBlock,
    // An attempt was made to declare a struct definition within an extern
    // block.
    StructDefInExternBlock,
    // An attempt was made to declare a struct definition within another struct
    StructDefInStructDef,
    // An attempt was made to declare an extern block within a struct
    // definition.
    ExternBlockInStructDef,
    // An extern block contained a declaration whose linkage was manually set to
    // internal.
    ExternBindingWithInternalLinkage,
    // An attempt was made to declare a namespace in a struct definition.
    NamespaceInStructDef,
    // An attempt was made to declare a module that already exists in the
    // current context.
    ModuleAlreadyExists,
    // An attempt was made to introduce a new name in a scope where the same
    // name already exists.
    NameAlreadyExists,
    // An attempt was made to shadow a reserved name.
    NameIsReserved,
    // A name was expected to refer to a type but did not.
    NameNotAType,
    // An attempt was made to introduce a symbol that is already in use.
    SymbolAlreadyExists,
    // An attempt was made to use a symbol that is reserved.
    SymbolIsReserved,
    // A type-of annotation has no way to type-check the inner expression.
    UncheckableTypeofAnnotation,
    // A function declaration contained duplicate parameter names.
    DuplicateFunctionParameterName,
    // An attempt was made to declare a function that conflicts with an existing
    // overload.
    FunctionOverloadConflict,
    // A function was declared in an extern block with a body.
    ExternBlockFuncWithBody,
    // A non-extern function was declared without a body.
    FuncWithoutBody,
    // A non-extern function has a variadic parameter.
    NonExternVariadicFunc,
    // A static variable declaration is missing a type annotation.
    StaticMissingTypeAnnotation,
    // A static variable was declared in an extern block with an initializer.
    ExternStaticWithInitializer,
    // An object annotation contained duplicate field names.
    DuplicateObjectAnnotationFieldName,
    // A struct field was declared with a name that duplicates another field in
    // the same struct.
    DuplicateStructFieldName,
    // A named type annotation could not be resolved.
    TypeNameNotFound,
    // A named type was found to be unsized.
    UnsizedNamedType,

    // Local type check error
    LocalTypeError = 5000,
    // An expression was visited as an lvalue, but cannot be an lvalue.
    NotAPossibleLValue,
    // A type mismatch was found in an expression.
    YieldTypeMismatch,
    // A type mismatch was found in a let variable declaration.
    LetTypeMismatch,
    // A type mismatch was found in a static variable declaration.
    StaticTypeMismatch,
    // A type mismatch was found in an assignment expression.
    AssignmentTypeMismatch,
    // A type mismatch was found between a function's default argument and its
    // declared parameter type.
    DefaultArgTypeMismatch,
    // A type mismatch was found between a function's body expression and its
    // declared return type.
    FunctionReturnTypeMismatch,
    // A type mismatch was found between a struct field's default expression and
    // its declared type.
    DefaultFieldTypeMismatch,
    // An array literal element had a type inconsistent with previous elements.
    ArrayElementTypeMismatch,
    // An attempt was made to allocate memory for an unsized type.
    UnsizedTypeAllocation,
    // A sizeof expression was found with an unsized type.
    SizeOfUnsizedType,
    // An alloc amount expression was not of an integer type.
    AllocAmountNotInteger,
    // An alloc initializer expression had a type mismatched with the explicit
    // allocation type.
    AllocInitTypeMismatch,
    // An rvalue expression has an unsized type.
    UnsizedRValue,
    // An name was not found in the symbol table.
    NameNotFound,
    // An name was matched to a non-BindingEntry node where one was expected.
    NotAVariable,
    // An attempt was made to call a non-callable type.
    NotACallable,
    // An name was visited as an lvalue, but was not declared with `var`.
    AssignToImmutable,
    // An attempt was made to create a mutable pointer/reference to an
    // immutable value.
    AddressOfImmutable,
    // An operator was found that cannot be used with the given expression type.
    OperatorNotValidForExpr,
    // An operator was found that cannot be used with the given types.
    NoOperatorOverload,
    // A negative sign was found on an unsigned type.
    NegativeOnUnsignedType,
    // A pointer dereference was attempted on a non-pointer type.
    DereferenceNonPointer,
    // An attempt was made to dereference a non-typed pointer (e.g., nullptr or
    // anyptr).
    DereferenceNonTypedPointer,
    // An attempt was made to implicitly dereference an expression too many
    // times.
    TooManyImplicitDereferences,
    // An attempt was made to deallocate a pointer outside of an unsafe context.
    DeallocOutsideUnsafeBlock,
    // An attempt was made to deallocate a non-raw-pointer type.
    DeallocNonRawPointer,
    // An attempt was made to deallocate a pointer of `nullptr` type.
    DeallocNullptr,
    // An access expression on a tuple had an index that was out of bounds.
    TupleIndexOutOfBounds,
    // An access expression was found where the right side was not an integer
    // literal.
    InvalidTupleAccess,
    // An attempt was made to access a member of an unsized type.
    UnsizedTypeMemberAccess,
    // An attempt was made to access a member that does not exist in the type.
    NonExistentMemberAccess,
    // An attempt was made to access an array element of an unsized type.
    UnsizedTypeArrayAccess,
    // An attempt was made to create a new instance of a type that is not a
    // struct type.
    NewInstNotStruct,
    // A new instance expression was found with a field name that does not exist
    // in the struct.
    NewInstUnknownField,
    // A new instance expression was found with a field name that has a type
    // that does not match the struct's field type.
    NewInstFieldTypeMismatch,
    // A new instance expression was found that is missing a required field.
    NewInstMissingRequiredField,
    // A cast expression was found that cannot perform the requested cast.
    InvalidCastOperation,
    // A control structure was found with a condition that does not have a
    // boolean type.
    ConditionNotBool,
    // A while loop was found that yields a non-unit type.
    WhileLoopYieldingNonVoid,
    // The branches of a conditional expression have mismatched types.
    ConditionalBranchTypeMismatch,
    // A yield statement was found outside of a local scope.
    YieldOutsideLocalScope,
    // A break statement was found outside of a loop.
    BreakOutsideLoop,
    // A continue statement was found outside of a loop.
    ContinueOutsideLoop,
    // A return statement was found outside of a function.
    ReturnOutsideFunction,
    // A pointer dereference was found outside of an unsafe block.
    PtrDerefOutsideUnsafeBlock,
    // No matching function overload was found for a function call.
    NoMatchingFunctionOverload,
    // Multiple matching function overloads were found for a function call.
    MultipleMatchingFunctionOverloads,
    // An array subscript expression was found where the index is not an
    // integer type.
    ArrayIndexNotInteger,

    // Local type check warning
    LocalTypeWarning = 5500,
    // A statement was found that is unreachable.
    UnreachableStatement,
    // A regular yield statement was found targeting a loop.
    YieldTargetingLoop,
    // An unsafe block was found that does not contain any unsafe statements.
    UnsafeBlockWithoutUnsafeStmt,
    // A cast expression was found that casts a value to its own type.
    CastToOwnType,

    // Backend error
    BackendError = 7000,
    // The JIT compiler could not find an entry point for the module to run.
    JITMissingEntryPoint,
    // The JIT compiler could not add a static library to the JIT.
    JITCannotAddStaticLibrary,
    // The JIT encountered an error while managing/linking its execution
    // session.
    JITSessionError,
    // The emitter cannot open the output file.
    FileIO,
    // The emitter failed to emit the intended file.
    EmitterCannotEmitFile,

    // Post-processing error
    PostProcessingError = 8000,

    // Post-processing warning
    PostProcessingWarning = 8500,
    // The symbol tree is in an inconsistent state with the JIT-compiled module.
    // This can be caused by REPL input being partially processed before being
    // discarded.
    SymbolTreeInInconsistentState,

    // Compiler malfunction error
    Malfunction = 9000,
    // An unknown error occurred.
    UnknownError,
    // A temporary error for unimplemented features.
    Unimplemented,
    // Error for testing purposes.
    TestError,
};

} // namespace nico

#endif // ERROR_CODE_H
