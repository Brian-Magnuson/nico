#ifndef NICO_CORE_SYMBOL_TREE_H
#define NICO_CORE_SYMBOL_TREE_H

#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <llvm/IR/DataLayout.h>

#include "nico_core/frontend/utils/ast_node.h"
#include "nico_core/frontend/utils/symbol_node.h"

namespace nico {

class FrontendContext;

/**
 * @brief A symbol tree that represents the structure of the program's symbols.
 *
 * All scopes/declarations are stored in this tree, which is used to resolve
 * identifiers and types.
 *
 * The tree structure enables identifiers with multiple parts to be resolved by
 * searching upward and downward through different scopes.
 */
class SymbolTree {
    // Whether or not the symbol tree has been modified since this flag was
    // cleared or the tree was created/reset.
    bool modified = false;

    /**
     * @brief Installs primitive types into the root scope of the symbol tree.
     */
    void install_primitive_types();

    /**
     * @brief Installs context-dependent types into the reserved scope of the
     * symbol tree.
     *
     * Context-dependent types are types that depend on the IR module context,
     * such as pointer-sized integer types (`intptr` and `uintptr`).
     *
     * @param data_layout The data layout of the target machine, used to
     * determine the size of context-dependent types.
     */
    void install_context_dependent_types(const llvm::DataLayout& data_layout);

    /**
     * @brief Attempts to fully resolve a name starting from a given scope and
     * searching downward.
     *
     * When a name is resolved, its node fields are set to the corresponding
     * nodes in the symbol tree. The name is considered fully resolved iff all
     * parts of the name are resolved to nodes.
     *
     * The searching scope is used as the starting point and is searched
     * downward. If the name cannot be resolved, the caller should reattempt
     * from the parent scope (upward search).
     *
     * If the name cannot be resolved, this function will not log an error.
     *
     * @param name The name to resolve.
     * @param searching_scope The scope to start searching from.
     * @return True if the name was fully resolved, false otherwise.
     */
    bool try_resolve_name_downward_from_scope(
        std::shared_ptr<Name> name,
        std::shared_ptr<Node::IScope> searching_scope
    );

public:
    // The root scope of the symbol tree, which is the top-level scope that
    // contains all other scopes.
    std::shared_ptr<Node::RootScope> root_scope;
    // A special scope for reserved names. Reserved names cannot be shadowed in
    // any scope. This scope is searched first, regardless of what scope is
    // currently active.
    std::shared_ptr<Node::RootScope> reserved_scope;

    // A map of user-defined symbols to their corresponding locations.
    std::unordered_map<std::string, std::optional<Location>> symbol_map;
    // A set of reserved symbols that cannot be used by user-defined nodes.
    std::unordered_set<std::string> reserved_symbols;

    // The current scope in the symbol tree, which is the scope that is
    // currently being modified or accessed.
    std::shared_ptr<Node::IScope> current_scope;
    // A list of unresolved types that have been encountered during type
    // checking.
    std::vector<std::shared_ptr<Node::UnresolvedType>> unresolved_type_nodes;

    /**
     * @brief Constructs a symbol tree with a root scope and installs primitive
     * types.
     *
     * @param data_layout The data layout of the target machine, used for
     * context-dependent types.
     */
    SymbolTree(const llvm::DataLayout& data_layout) { initialize(data_layout); }

    ~SymbolTree() { nico::Node::LocalScope::reset_counters(); }

    /**
     * @brief Initializes the symbol tree. Can also be used to reset the symbol
     * tree to its initial state.
     *
     * This function will reset the root scope to a new instance of
     * Node::RootScope and set the current scope to the root scope. It also
     * installs primitive types into the root scope.
     *
     * This function should be called before starting a new type-checking pass
     * or when reinitializing the symbol tree.
     *
     * @param data_layout The data layout of the target machine, used for
     * context-dependent types.
     */
    void initialize(const llvm::DataLayout& data_layout);

    /**
     * @brief Checks if the symbol tree has been modified since the last
     * reset or since this flag was last cleared.
     *
     * @return True if the symbol tree has been modified, false otherwise.
     */
    bool was_modified() const { return modified; }

    /**
     * @brief Clears the modified flag, indicating that the symbol tree is
     * considered unmodified.
     */
    void clear_modified() { modified = false; }

    /**
     * @brief Registers a node's symbol in the symbol tree.
     *
     * The symbol and the node will be added to the symbol map.
     * If the symbol already exists the function will emit an error and return
     * false.
     *
     * If no symbol is provided, one will be created based on the node's
     * position within the tree.
     * The autogenerated symbol is guaranteed to be unique. It may contain a
     * suffix with a number to ensure uniqueness.
     *
     * @param node The node whose symbol is to be registered.
     * @param symbol An optional symbol to register. If not provided, a symbol
    will be generated.
     * @return True if the symbol was registered successfully, false otherwise.
     */
    bool register_symbol(
        std::shared_ptr<Node> node,
        std::optional<std::string> symbol = std::nullopt
    );

    /**
     * @brief Checks if a name is reserved in the symbol tree.
     *
     * This function does not log any errors. It simply checks if the name is
     * reserved.
     *
     * Reserved names are names that have a special meaning in the language.
     * E.g., "i32", "f64", "bool"
     *
     * A name is reserved if its short name is used in the tree's reserved
     * scope.
     *
     * @param name The name to check.
     * @return True if the name is reserved, false otherwise.
     */
    bool is_name_reserved(const std::string& name) const;

    /**
     * @brief Adds a new module to the symbol tree, then enters the module
     * scope.
     *
     * If successful, this function returns the newly created module node.
     *
     * If the name already exists, this function does not add the module and
     * returns nullopt.
     *
     * @param short_name The short name of the module.
     * @param location The location in the source code where this module is
     * introduced.
     * @param is_complete_module Whether this module is the complete module to
     * be added. If true, the module will be sealed and cannot be combined with
     * other sealed modules of the same name. Defaults to true.
     * @return std::optional<std::shared_ptr<Node::Module>> The newly created
     * module node if successful, or nullopt if not.
     */
    std::optional<std::shared_ptr<Node::Module>> add_module(
        std::string_view short_name,
        const Location& location,
        bool is_complete_module = true
    );

    /**
     * @brief Adds module nodes to the symbol tree based on a multi-part name,
     * then enters the deepest module scope.
     *
     * If successful, this function returns the newly created module node.
     *
     * If the name already exists, this function does not add the module and
     * returns nullopt.
     *
     * @param name The multi-part name of the module.
     * @param is_complete_module Whether this module is the complete module to
     * be added. If true, the module will be sealed and cannot be combined with
     * other sealed modules of the same name. Defaults to true.
     * @return std::optional<std::shared_ptr<Node::Module>> The newly created
     * module node if successful, or nullopt if not.
     */
    std::optional<std::shared_ptr<Node::Module>>
    add_module(std::shared_ptr<Name> name, bool is_complete_module = true);

    /**
     * @brief Adds a new namespace to the symbol tree, then enters the namespace
     * scope.
     *
     * If successful, this function returns the newly created namespace node.
     *
     * If the current scope does not allow namespaces, this function does not
     * add the namespace and returns nullopt.
     *
     * If the name already exists, this function does not add the namespace and
     * returns nullopt.
     *
     * @param name The name of the namespace.
     * @return std::optional<std::shared_ptr<Node::Namespace>> The newly created
     * namespace node if successful, or nullopt if not.
     */
    std::optional<std::shared_ptr<Node::Namespace>>
    add_namespace(std::shared_ptr<Token> token);

    /**
     * @brief Adds a new extern block to the symbol tree, then enters the extern
     * block scope.
     *
     * If successful, this function returns the newly created extern block node.
     *
     * If the current scope does not allow extern blocks, this function does not
     * add the extern block and returns nullopt.
     *
     * If the name already exists, this function does not add the extern block
     * and returns nullopt.
     *
     * @param token The token representing the extern block identifier.
     * @return std::optional<std::shared_ptr<Node::ExternBlock>> The newly
     * created extern block node if successful, or nullopt if not.
     */
    std::optional<std::shared_ptr<Node::ExternBlock>>
    add_extern_block(std::shared_ptr<Token> token);

    /**
     * @brief Adds a type definition to the symbol tree.
     *
     * If the name already exists, or the current scope does not allow type
     * definitions, this function does not add the type definition and returns
     * nullopt.
     * An error will also be reported.
     *
     * @param token The token representing the type definition identifier.
     * @param type The type being defined by this type definition.
     * @return std::optional<std::shared_ptr<Node::TypeDef>> The newly created
     * type definition node if successful, or nullopt if not.
     */
    std::optional<std::shared_ptr<Node::TypeDef>>
    add_type_def(std::shared_ptr<Token> token, std::shared_ptr<Type> type);

    /**
     * @brief Adds a struct definition to the symbol tree, then enters the
     * struct definition scope.
     *
     * If the struct definition already exists, or the current scope does not
     * allow structs, this function does not add the struct and returns nullopt.
     *
     * @param token The token representing the struct definition identifier.
     * @return std::optional<std::shared_ptr<Node::StructDef>> The struct
     * definition if added successfully, or nullopt if not.
     */
    std::optional<std::shared_ptr<Node::StructDef>>
    add_struct_def(std::shared_ptr<Token> token, bool is_class = false);

    /**
     * @brief Adds a new local scope to the symbol tree, then enters the local
     * scope.
     *
     * @param block The block expression representing the local scope.
     * @return std::optional<std::shared_ptr<Node::LocalScope>> The local scope
     * if added successfully, or nullopt if not.
     */
    std::optional<std::shared_ptr<Node::LocalScope>>
    add_local_scope(std::shared_ptr<Expr::Block> block);

    /**
     * @brief Exits the current scope and returns to the parent scope.
     *
     * If the current scope is the root scope, this function does nothing and
     * returns std::nullopt.
     *
     * If the current scope is a local scope, its set of declared variables is
     * cleared upon exit.
     *
     * @return std::optional<std::shared_ptr<Node::IScope>> The parent scope if
     * it exists, or std::nullopt if there is no parent scope (i.e., if the
     * current scope is the root scope).
     */
    std::optional<std::shared_ptr<Node::IScope>> exit_scope();

    /**
     * @brief Attempts to resolve a name from a specific scope.
     *
     * When a name is resolved, its node fields are set to the corresponding
     * nodes in the symbol tree. The name is considered fully resolved iff all
     * parts of the name are resolved to nodes.
     *
     * Search starts at the specified scope and searches downward. If the name
     * cannot be resolved, the search is reattempted from the parent scope. This
     * process continues until the name is resolved or there are no more parent
     * scopes to search.
     *
     * If the name cannot be resolved, this function will return false, but will
     * not log an error.
     * If the caller requires the name to be resolved, then the caller is
     * responsible for logging an error if this function returns false.
     *
     * @param name The name to resolve.
     * @param searching_scope The scope to search within.
     * @return True if the name was fully resolved, false otherwise.
     */
    bool try_resolve_name_from_scope(
        std::shared_ptr<Name> name,
        std::shared_ptr<Node::IScope> searching_scope
    );

    /**
     * @brief Attempts to fully resolve a name starting from the current scope.
     *
     * When a name is resolved, its node fields are set to the corresponding
     * nodes in the symbol tree. The name is considered fully resolved iff all
     * parts of the name are resolved to nodes.
     *
     * Search starts at the current scope and searches downward. If the name
     * cannot be resolved, the search is reattempted from the parent scope. This
     * process continues until the name is resolved or there are no more parent
     * scopes to search.
     *
     * If the name cannot be resolved, this function will return false, but will
     * not log an error.
     * If the caller requires the name to be resolved, then the caller is
     * responsible for logging an error if this function returns false.
     *
     * @param name The name to resolve.
     * @return True if the name was fully resolved, false otherwise.
     */
    bool try_resolve_name(std::shared_ptr<Name> name);

    /**
     * @brief Retrieves the nearest local scope of the specified kind, starting
     * from the current scope and searching upward.
     *
     * This function is useful for determining if the current scope is within a
     * loop or function.
     *
     * @param kind The kind of scope to search for.
     * @return The nearest local scope of the specified kind, or std::nullopt if
     * none is found or if the current scope is not a local scope.
     */
    std::optional<std::shared_ptr<Node::LocalScope>>
    get_local_scope_of_kind(Expr::Block::Kind kind) const;

    /**
     * @brief Adds a binding entry to the symbol tree in the current scope.
     *
     * This function is for variables, properties, and non-overloadable
     * functions. For overloadable functions, use add_overloadable_func instead.
     *
     * If the binding name already exists in the current scope, this function
     * does not add the binding and returns nullopt.
     *
     * Because a binding entry carries a type object, the binding's type must be
     * resolved before being added to the symbol tree.
     *
     * @param binding The binding to add.
     * @param linkage The linkage of this binding entry.
     * @param custom_symbol An optional custom symbol to register for this
     * binding. If not provided, a symbol will be generated based on the
     * binding's position in the tree.
     * @return std::optional<std::shared_ptr<Node>> The binding entry if added
     * successfully, or nullopt if not.
     */
    std::optional<std::shared_ptr<Node::BindingEntry>> add_binding_entry(
        const Binding& binding,
        Linkage linkage,
        std::optional<std::string> custom_symbol = std::nullopt
    );

    /**
     * @brief Adds an overloadable function to the symbol tree in the current
     * scope.
     *
     * This function is for overloadable functions. For other binding entries,
     * use add_binding_entry instead.
     *
     * If the function name does not exist, a new overload group will be created
     * and the function will be added to it.
     *
     * If the function name already exists, but does not refer to an overload
     * group, this function does not add the function and returns nullopt.
     *
     * If the function overload group is found, but the new function conflicts
     * with an existing function, the function is not added and returns nullopt.
     *
     * @param binding The binding to add.
     * @return std::optional<std::shared_ptr<Node::BindingEntry>> The binding
     * entry if added successfully, or nullopt if not.
     */
    std::optional<std::shared_ptr<Node::BindingEntry>>
    add_overloadable_func(const Binding& binding);

    /**
     * @brief Adds an unresolved type to the symbol tree based on a name
     * reference annotation.
     *
     * @param name The name associated with this unresolved type.
     * @return std::shared_ptr<Node::UnresolvedType> A node representing the
     * unresolved type, which can be resolved later when more information is
     * available.
     */
    std::shared_ptr<Node::UnresolvedType>
    add_unresolved_type(std::shared_ptr<Name> name);

    /**
     * @brief Attempts to resolve all unresolved types in the symbol tree.
     *
     * This function should be called at the end of declaration space, after all
     * types have been declared.
     *
     * Resolved types are checked to make sure they have a finite size.
     * If a type cannot be resolved, or if a resolved type does not have a
     * finite size, this function will log an error and return false.
     *
     * @return True if all unresolved types were resolved successfully, false
     * otherwise.
     */
    bool resolve_unresolved_types();

    /**
     * @brief Checks if the current context is unsafe.
     *
     * An unsafe context is a context in which unsafe language features are
     * allowed (e.g. dereferencing raw pointers).
     *
     * The context is considered unsafe if the current scope is a local scope,
     * and that local scope is tied to a block marked as unsafe.
     *
     * @return True if the current context is unsafe, false otherwise.
     */
    bool is_context_unsafe() const;

    /**
     * @brief Returns a string representation of the symbol tree.
     *
     * The string representation uses indentation to represent the tree
     * structure.
     *
     * @return std::string A string representation of the symbol tree.
     */
    std::string to_tree_string() const;
};

} // namespace nico

#endif // NICO_CORE_SYMBOL_TREE_H
