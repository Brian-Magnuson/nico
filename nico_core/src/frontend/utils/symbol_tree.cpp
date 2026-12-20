#include "nico_core/frontend/utils/symbol_tree.h"

#include <vector>

#include "nico_core/frontend/utils/type_node.h"
#include "nico_core/shared/diagnostics.h"
#include "nico_core/shared/sets.h"
#include "nico_core/shared/utils.h"

namespace nico {

void SymbolTree::install_primitive_types() {
    modified = true;
    std::vector<std::shared_ptr<Node::PrimitiveType>> primitive_types = {
        Node::PrimitiveType::create(
            reserved_scope,
            "i8",
            std::make_shared<Type::Int>(true, 8)
        ),
        Node::PrimitiveType::create(
            reserved_scope,
            "i16",
            std::make_shared<Type::Int>(true, 16)
        ),
        Node::PrimitiveType::create(
            reserved_scope,
            "i32",
            std::make_shared<Type::Int>(true, 32)
        ),
        Node::PrimitiveType::create(
            reserved_scope,
            "i64",
            std::make_shared<Type::Int>(true, 64)
        ),
        Node::PrimitiveType::create(
            reserved_scope,
            "u8",
            std::make_shared<Type::Int>(false, 8)
        ),
        Node::PrimitiveType::create(
            reserved_scope,
            "u16",
            std::make_shared<Type::Int>(false, 16)
        ),
        Node::PrimitiveType::create(
            reserved_scope,
            "u32",
            std::make_shared<Type::Int>(false, 32)
        ),
        Node::PrimitiveType::create(
            reserved_scope,
            "u64",
            std::make_shared<Type::Int>(false, 64)
        ),
        Node::PrimitiveType::create(
            reserved_scope,
            "f32",
            std::make_shared<Type::Float>(32)
        ),
        Node::PrimitiveType::create(
            reserved_scope,
            "f64",
            std::make_shared<Type::Float>(64)
        ),
        Node::PrimitiveType::create(
            reserved_scope,
            "bool",
            std::make_shared<Type::Bool>()
        ),
        Node::PrimitiveType::create(
            reserved_scope,
            "str",
            std::make_shared<Type::Str>()
        ),
        Node::PrimitiveType::create(
            reserved_scope,
            "anyptr",
            std::make_shared<Type::Anyptr>()
        )
    };
    for (auto& ptype : primitive_types) {
        reserved_scope->children[ptype->short_name] = ptype;
        ptype->symbol = reserved_scope->symbol + "::" + ptype->short_name;
        reserved_symbols.insert(ptype->symbol);
    }

    modified = true;
}

void SymbolTree::install_context_dependent_types(
    const llvm::DataLayout& data_layout
) {
    modified = true;

    std::vector<std::shared_ptr<Node::PrimitiveType>> context_dependent_types =
        {Node::PrimitiveType::create(
             reserved_scope,
             "isized",
             std::make_shared<Type::Int>(
                 true,
                 data_layout.getPointerSizeInBits(),
                 true
             )
         ),
         Node::PrimitiveType::create(
             reserved_scope,
             "usized",
             std::make_shared<Type::Int>(
                 false,
                 data_layout.getPointerSizeInBits(),
                 true
             )
         )};
    for (auto& ctype : context_dependent_types) {
        reserved_scope->children[ctype->short_name] = ctype;
        ctype->symbol = reserved_scope->symbol + "::" + ctype->short_name;
        reserved_symbols.insert(ctype->symbol);
    }

    modified = true;
}

bool SymbolTree::try_resolve_name_downward_from_scope(
    std::shared_ptr<Name> name, std::shared_ptr<Node::IScope> searching_scope
) {
    // If the NameRef has a base...
    if (name->base.has_value()) {
        if (!try_resolve_name_downward_from_scope(
                name->base.value(),
                searching_scope
            )) {
            // If we could not resolve the base, return false.
            return false;
        }
        // Ensure the base's node is a scope.
        auto base_scope = std::dynamic_pointer_cast<Node::IScope>(
            name->base.value()->node.lock()
        );
        if (!base_scope) {
            // This isn't necesarily an error.
            // It could be we just didn't search high enough.
            return false;
        }
        // Search from the base scope for the identifier.
        auto it =
            base_scope->children.find(std::string(name->identifier->lexeme));
        if (it == base_scope->children.end()) {
            // This isn't necessarily an error.
            // It could be we just didn't search high enough.
            return false;
        }
        name->node = it->second;
        return true;
    }
    // If the NameRef does not have a base...
    else {
        auto it = searching_scope->children.find(
            std::string(name->identifier->lexeme)
        );
        if (it == searching_scope->children.end()) {
            // This isn't necessarily an error.
            // It could be we just didn't search high enough.
            return false;
        }
        name->node = it->second;
        return true;
    }
}

void SymbolTree::initialize(const llvm::DataLayout& data_layout) {
    root_scope = Node::RootScope::create();
    root_scope->symbol = "";
    current_scope = root_scope;
    reserved_scope = Node::RootScope::create(":");
    reserved_scope->symbol = ":";
    reserved_symbols = {"", ":", "main", "$script", "$panicking"};
    modified = false;

    install_primitive_types();
    install_context_dependent_types(data_layout);
}

bool SymbolTree::register_symbol(
    std::shared_ptr<Node> node, std::optional<std::string> symbol
) {
    bool is_symbol_autogenerated = !symbol.has_value();
    std::string default_symbol;

    if (PTR_INSTANCEOF(node->parent.lock(), Node::Module) &&
        !PTR_INSTANCEOF(node, Node::Module)) {
        // If the node is a non-module child of a module, the symbol parts are
        // separated by `:::` instead of `::`.
        default_symbol = node->parent.lock()->symbol + ":::" + node->short_name;
    }
    else {
        default_symbol = node->parent.lock()->symbol + "::" + node->short_name;
    }

    std::string the_symbol = symbol.value_or(default_symbol);
    auto locatable_node = std::dynamic_pointer_cast<Node::ILocatable>(node);

    if (reserved_symbols.contains(the_symbol)) {
        Diagnostics::inst().emit_error(
            Err::SymbolIsReserved,
            "Symbol `" + the_symbol + "` is reserved and cannot be used.",
            locatable_node ? std::optional(locatable_node->location)
                           : std::nullopt
        );
        return false;
    }

    // At this point, the symbol is not reserved.

    auto it = symbol_map.find(the_symbol);
    if (it != symbol_map.end()) {
        if (is_symbol_autogenerated) {
            unsigned long long counter = 1;
            while (symbol_map.contains(the_symbol)) {
                // If the symbol was autogenerated, keep generating new symbols
                // until we find one that is not in use.
                the_symbol = node->parent.lock()->symbol +
                             "::" + node->short_name + "$" +
                             std::to_string(counter++);
            }
            // You would need to generate over 18 quintillion symbols to cause
            // an infinite loop here.
            // Your system would probably run out of memory long before that.

            node->symbol = the_symbol;
            symbol_map[the_symbol] =
                locatable_node ? std::optional(locatable_node->location)
                               : std::nullopt;
            modified = true;
            return true;
        }

        // If the symbol is already in use by another node...
        Diagnostics::inst().emit_error(
            Err::SymbolAlreadyExists,
            "Symbol `" + the_symbol + "` already exists.",
            locatable_node ? std::optional(locatable_node->location)
                           : std::nullopt
        );
        if (it->second.has_value()) {
            Diagnostics::inst().emit_note(
                "Previous declaration of symbol `" + the_symbol +
                    "` found here.",
                it->second.value()
            );
        }

        // Regardless, we cannot register the symbol.
        return false;
    }

    // Register the symbol.
    node->symbol = the_symbol;
    symbol_map[the_symbol] =
        locatable_node ? std::optional(locatable_node->location) : std::nullopt;
    modified = true;
    return true;
}

bool SymbolTree::is_name_reserved(const std::string& name) const {
    return reserved_scope->children.contains(name);
}

std::optional<std::shared_ptr<Node::Module>> SymbolTree::add_module(
    std::string_view short_name,
    const Location& location,
    bool is_complete_module
) {

    std::string identifier_lexeme = std::string(short_name);
    std::optional<std::shared_ptr<nico::Node>> existing_node_opt =
        current_scope->children.at(identifier_lexeme);

    // Node already exists...
    if (existing_node_opt.has_value()) {
        auto existing_node = existing_node_opt.value();
        // Node is not a module...
        if (!PTR_INSTANCEOF(existing_node, Node::Module)) {
            Diagnostics::inst().emit_error(
                Err::NameAlreadyExists,
                "Name `" + identifier_lexeme +
                    "` already exists in the current scope.",
                location
            );
            Diagnostics::inst().emit_note(
                "Previous declaration of name `" + identifier_lexeme +
                    "` found here.",
                std::dynamic_pointer_cast<Node::ILocatable>(existing_node)
                    ->location
            );
            return std::nullopt;
        }
        // Node *is* a module...
        auto module_node =
            std::dynamic_pointer_cast<Node::Module>(existing_node);
        // If both the existing module and the new module are sealed, we cannot
        // combine them.
        if (is_complete_module && module_node->is_sealed) {
            Diagnostics::inst().emit_error(
                Err::ModuleAlreadyExists,
                "Module `" + identifier_lexeme +
                    "` already exists in this context and cannot be re-opened.",
                location
            );
            Diagnostics::inst().emit_note(
                "Previous declaration of module `" + identifier_lexeme +
                    "` found here.",
                std::dynamic_pointer_cast<Node::ILocatable>(existing_node)
                    ->location
            );
            return std::nullopt;
        }
        // If the existing node is a module, we enter that module's scope.
        current_scope = module_node;
        return module_node;
    }
    // Node does not already exist, so we create a new module node.

    auto new_node = Node::Module::create(
        current_scope,
        short_name,
        location,
        is_complete_module
    );
    auto ok = current_scope->add_child(*this, new_node);
    if (!ok) {
        return std::nullopt;
    }
    current_scope = new_node;

    return new_node;
}

std::optional<std::shared_ptr<Node::Module>>
SymbolTree::add_module(std::shared_ptr<Name> name, bool is_complete_module) {
    if (is_complete_module) {
        current_scope = root_scope; // If the module is to be sealed, we must
                                    // enter the root scope first.
    }

    // Save the current scope in case the recursive call fails.
    auto original_scope = current_scope;

    // If the name has a base, we add modules for the base first.
    if (name->base.has_value()) {
        auto base_module = add_module(name->base.value(), false);
        // If this call fails, it might've entered one of the modules in the
        // base name. So we need to restore the original scope.
        if (!base_module.has_value()) {
            current_scope = original_scope;
            return std::nullopt;
        }
    }
    auto new_node = add_module(
        name->identifier->lexeme,
        name->identifier->location,
        is_complete_module
    );
    // If this call fails, it won't enter the module scope it creates.
    // But, we might've entered one of the modules in the base name. So we need
    // to restore the original scope here too.
    if (!new_node.has_value()) {
        // TODO: When this fails, the base module and its base modules may still
        // exist in the symbol tree. We may want to remove them.

        current_scope = original_scope;
        return std::nullopt;
    }
    return new_node.value();
}

std::optional<std::shared_ptr<Node::Namespace>>
SymbolTree::add_namespace(std::shared_ptr<Token> token) {
    auto new_node = Node::Namespace::create(current_scope, token);
    auto ok = current_scope->add_child(*this, new_node);
    if (!ok) {
        return std::nullopt;
    }
    current_scope = new_node;

    return new_node;
}

std::optional<std::shared_ptr<Node::ExternBlock>>
SymbolTree::add_extern_block(std::shared_ptr<Token> token) {
    auto new_node = Node::ExternBlock::create(current_scope, token);
    auto ok = current_scope->add_child(*this, new_node);
    if (!ok) {
        return std::nullopt;
    }
    current_scope = new_node;

    return new_node;
}

std::optional<std::shared_ptr<Node::TypeDef>> SymbolTree::add_type_def(
    std::shared_ptr<Token> token, std::shared_ptr<Type> type
) {
    auto new_node = Node::TypeDef::create(current_scope, token, type);
    auto ok = current_scope->add_child(*this, new_node);
    if (!ok) {
        return std::nullopt;
    }

    return new_node;
}

std::optional<std::shared_ptr<Node::StructDef>>
SymbolTree::add_struct_def(std::shared_ptr<Token> token, bool is_class) {
    auto new_node = Node::StructDef::create(current_scope, token, is_class);
    auto ok = current_scope->add_child(*this, new_node);
    if (!ok) {
        return std::nullopt;
    }
    current_scope = new_node;
    return new_node;
}

std::optional<std::shared_ptr<Node::LocalScope>>
SymbolTree::add_local_scope(std::shared_ptr<Expr::Block> block) {
    auto new_local_scope = Node::LocalScope::create(current_scope, block);
    current_scope->local_scopes.push_back(new_local_scope);

    new_local_scope->symbol =
        current_scope->symbol +
        (PTR_INSTANCEOF(new_local_scope->parent.lock(), Node::Module) ? ":::"
                                                                      : "::") +
        new_local_scope->short_name;

    current_scope = new_local_scope;
    modified = true;
    return new_local_scope;
}

std::optional<std::shared_ptr<Node::IScope>> SymbolTree::exit_scope() {
    if (current_scope->parent.expired()) {
        return std::nullopt; // Cannot exit root scope
    }

    current_scope = current_scope->parent.lock();
    modified = true;
    return current_scope;
}

bool SymbolTree::try_resolve_name_from_scope(
    std::shared_ptr<Name> name, std::shared_ptr<Node::IScope> searching_scope
) {
    bool found = false;

    // First, search the reserved scope.
    if (try_resolve_name_downward_from_scope(name, reserved_scope)) {
        found = true;
    }

    // If not found, search from the searching scope upward.
    while (!found && searching_scope) {
        if (try_resolve_name_downward_from_scope(name, searching_scope)) {
            found = true;
        }
        searching_scope = searching_scope->parent.lock();
    }

    if (!found) {
        return false;
    }

    // If the resolved name is an OverloadGroup with exactly one overload, set
    // the name's node to the single overload instead.
    if (auto overload_group =
            std::dynamic_pointer_cast<Node::OverloadGroup>(name->node.lock())) {
        if (overload_group->overloads.size() == 1) {
            name->node = overload_group->overloads.at(0);
        }
    }
    // This actually isn't needed for the code to compile. But it makes it
    // easier for the user when working with overloadable functions with only
    // one overload.
    // It's also an optimization to avoid checking the overload
    // group later.

    return true;
}

bool SymbolTree::try_resolve_name(std::shared_ptr<Name> name) {
    return try_resolve_name_from_scope(name, current_scope);
}

std::optional<std::shared_ptr<Node::LocalScope>>
SymbolTree::get_local_scope_of_kind(Expr::Block::Kind kind) const {
    auto current = current_scope;
    while (current) {
        if (auto local_scope =
                std::dynamic_pointer_cast<Node::LocalScope>(current)) {
            // If this is a local scope, check if it matches the kind.
            if (local_scope->block && local_scope->block->kind == kind) {
                return local_scope;
            }
        }
        else {
            // If this scope is not a local scope, stop searching.
            break;
        }
        current = current->parent.lock();
    }
    return std::nullopt;
}

std::optional<std::shared_ptr<Node::BindingEntry>>
SymbolTree::add_binding_entry(
    const Binding& binding,
    Linkage linkage,
    std::optional<std::string> custom_symbol
) {
    // Make sure the name is not reserved.
    if (auto node = reserved_scope->children.at(binding.name)) {
        Diagnostics::inst().emit_error(
            Err::NameIsReserved,
            "Name `" + std::string(binding.name) +
                "` is reserved and cannot be used.",
            binding.location
        );
        return std::nullopt;
    }

    // Make sure the name does not already exist in the current scope.
    if (auto node = current_scope->children.at(binding.name)) {
        Diagnostics::inst().emit_error(
            Err::NameAlreadyExists,
            "Name `" + binding.name + "` already exists in the current scope.",
            binding.location
        );
        if (PTR_INSTANCEOF(node.value(), Node::OverloadGroup) &&
            Type::is_a<Type::Function>(binding.type)) {
            // The binding being declared is a non-overloadable function, but
            // there is an overload group with the same name.
            Diagnostics::inst().emit_note(
                "This is a non-overloadable function, which cannot share a "
                "name with an overloadable function."
            );
        }
        if (auto locatable =
                std::dynamic_pointer_cast<Node::ILocatable>(node.value())) {
            Diagnostics::inst().emit_note(
                "Previous declaration here.",
                locatable->location
            );
        }
        return std::nullopt;
    }

    auto new_node = Node::BindingEntry::create(current_scope, binding, linkage);
    current_scope->children[new_node->short_name] = new_node;

    bool ok = register_symbol(new_node, custom_symbol);
    if (!ok) {
        return std::nullopt;
    }

    modified = true;

    return new_node;
}

std::optional<std::shared_ptr<Node::BindingEntry>>
SymbolTree::add_overloadable_func(const Binding& binding) {
    // Make sure the name is not reserved.
    if (auto node = reserved_scope->children.at(binding.name)) {
        Diagnostics::inst().emit_error(
            Err::NameIsReserved,
            "Name `" + binding.name + "` is reserved and cannot be used.",
            binding.location
        );
        return std::nullopt;
    }

    // Check if the name already exists.
    std::shared_ptr<Node::OverloadGroup> overload_group;

    if (auto node = current_scope->children.at(binding.name)) {
        if (auto existing_overload_group =
                std::dynamic_pointer_cast<Node::OverloadGroup>(node.value())) {
            // If existing name is an overload group, add to it.
            overload_group = existing_overload_group;
        }
        else {
            // If existing name is not an overload group...
            Diagnostics::inst().emit_error(
                Err::NameAlreadyExists,
                "Name `" + binding.name +
                    "` already exists in the current scope and is not an "
                    "overloadable function.",
                binding.location
            );
            if (auto locatable =
                    std::dynamic_pointer_cast<Node::ILocatable>(node.value())) {
                Diagnostics::inst().emit_note(
                    "Previous declaration here.",
                    locatable->location
                );
            }
            return std::nullopt;
        }
    }
    else {
        // If name does not exist, create a new overload group.
        overload_group = Node::OverloadGroup::create(
            current_scope,
            binding.name,
            binding.location
        );
        current_scope->children[overload_group->short_name] = overload_group;
        modified = true;

        bool ok = register_symbol(overload_group);
        if (!ok) {
            return std::nullopt;
        }
    }

    auto func_type = std::dynamic_pointer_cast<Type::Function>(binding.type);
    if (!func_type)
        panic("Binding added as overloadable function is not a function.");
    auto [m_f1, d_f1] = func_type->get_param_sets();

    // Check for overload conflicts.
    std::vector<std::shared_ptr<Node::BindingEntry>> conflicts;
    for (const auto& existing_overload : overload_group->overloads) {
        auto existing_func_type = std::dynamic_pointer_cast<Type::Function>(
            existing_overload->binding.type
        );
        if (!existing_func_type)
            panic("Existing overload in overload group is not a function.");
        auto [m_f2, d_f2] = existing_func_type->get_param_sets();
        auto conflict_found =
            sets::equals(m_f1, m_f2) ||
            (sets::subset(m_f2, m_f1) &&
             sets::subseteq(sets::difference(m_f1, m_f2), d_f1)) ||
            (sets::subset(m_f1, m_f2) &&
             sets::subseteq(sets::difference(m_f2, m_f1), d_f2));

        if (conflict_found) {
            conflicts.push_back(existing_overload);
        }
    }
    if (!conflicts.empty()) {
        Diagnostics::inst().emit_error(
            Err::FunctionOverloadConflict,
            "Function overload conflict for function `" + binding.name + "`.",
            binding.location
        );
        for (const auto& conflict : conflicts) {
            if (auto locatable =
                    std::dynamic_pointer_cast<Node::ILocatable>(conflict)) {
                Diagnostics::inst().emit_note(
                    "Conflicting overload declared here.",
                    locatable->location
                );
            }
            Diagnostics::inst().emit_note(
                "Two function overloads conflict if they have the same "
                "set of parameters, or if one set of parameters is a "
                "superset of the other, differing only by optional "
                "parameters."
            );
        }
        return std::nullopt;
    }

    auto new_node =
        Node::BindingEntry::create(current_scope, binding, Linkage::Internal);
    auto custom_symbol = overload_group->symbol + "$" +
                         std::to_string(overload_group->overloads.size() + 1);
    bool ok = register_symbol(new_node, custom_symbol);
    if (!ok) {
        return std::nullopt;
    }
    overload_group->overloads.push_back(new_node);
    modified = true;

    return new_node;
}

std::shared_ptr<Node::UnresolvedType>
SymbolTree::add_unresolved_type(std::shared_ptr<Name> name) {
    auto new_node = Node::UnresolvedType::create(name, current_scope);
    unresolved_type_nodes.push_back(new_node);

    modified = true;
    return new_node;
}

bool SymbolTree::is_context_unsafe() const {
    auto local_scope =
        std::dynamic_pointer_cast<Node::LocalScope>(current_scope);
    return local_scope && local_scope->block->is_unsafe;
}

bool SymbolTree::resolve_unresolved_types() {
    bool has_error = false;

    std::vector<std::shared_ptr<Type::Named>> pending_validity_check;

    // First, attempt to resolve all unresolved types.
    for (const auto& node : unresolved_type_nodes) {
        auto name = node->name.lock();
        auto name_found = try_resolve_name_from_scope(name, node->scope.lock());
        if (!name_found) {
            Diagnostics::inst().emit_error(
                Err::TypeNameNotFound,
                "Could not resolve type name `" +
                    std::string(name->identifier->lexeme) + "`.",
                name->identifier->location
            );
            has_error = true;
            continue;
        }
        auto type_node =
            std::dynamic_pointer_cast<Node::ITypeNode>(name->node.lock());
        // Confirm that the resolved name is indeed a type.
        if (!type_node) {
            Diagnostics::inst().emit_error(
                Err::NameNotAType,
                "Name reference `" + std::string(name->identifier->lexeme) +
                    "` does not refer to a type.",
                name->identifier->location
            );
            has_error = true;
            continue;
        }
        node->referencing_type_object->node = type_node;
        pending_validity_check.push_back(node->referencing_type_object);
    }
    // Next, check for any unsized named types, which are not allowed.
    for (const auto& type : pending_validity_check) {
        if (!type->is_definitely_sized()) {
            auto node = type->node.lock();
            // Node should always be locatable; only primitive types are not
            // locatable, and they are always be resolved.
            auto locatable = std::dynamic_pointer_cast<Node::ILocatable>(node);
            if (locatable == nullptr) {
                panic("Named type node is not locatable.");
            }
            Diagnostics::inst().emit_error(
                Err::UnsizedNamedType,
                "Unsized named type `" + type->to_string() +
                    "` is not allowed.",
                locatable->location
            );
            Diagnostics::inst().emit_note(
                "A named type may be unsized if it is excessively deep due to "
                "possible infinite recursion or if it contains another unsized "
                "type."
            );
            has_error = true;
        }
    }
    return !has_error;
}

std::string SymbolTree::to_tree_string() const {
    std::string result;
    result += "RESERVED SCOPE:\n";
    result += reserved_scope->to_tree_string(2);
    result += "\nMAIN TREE:\n";
    result += root_scope->to_tree_string(2);
    return result;
}

} // namespace nico
