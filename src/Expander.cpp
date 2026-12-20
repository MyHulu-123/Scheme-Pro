#include "Expander.h"
#include "Exception.h"

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace Expander {
    using namespace Datum_Utility;

    namespace {
        Datum symbol(const std::string& name) {
            return Datum(std::make_shared<SymbolDatum>(name));
        }

        Datum boolean(bool value) {
            return Datum(std::make_shared<BooleanDatum>(value));
        }

        Datum make_list(const std::vector<Datum>& items) {
            Datum result = NilAccessor::nil_datum();
            for (auto it = items.rbegin(); it != items.rend(); it++) {
                result = Datum(std::make_shared<PairDatum>(std::pair{*it, std::move(result)}));
            }
            return result;
        }

        std::vector<Datum> unpack_list(Datum current) {
            std::vector<Datum> items;
            while (current.getType() == Datum_Type::D_Pair) {
                const auto pair = std::static_pointer_cast<PairDatum>(current.base);
                items.push_back(pair->value.first);
                current = pair->value.second;
            }

            if (current.getType() != Datum_Type::D_NIL) {
                throw SchemeException::Expander_Error(
                    "Expected a proper expression list");
            }
            return items;
        }

        const SymbolDatum* as_symbol(const Datum& datum) {
            return dynamic_cast<const SymbolDatum*>(datum.base.get());
        }

        bool named(const Datum& datum, const std::string& name) {
            const auto* value = as_symbol(datum);
            return value && value->value == name;
        }

        template<class T>
        bool same_value(const Datum& left, const Datum& right) {
            return static_cast<const T&>(*left.base).value ==
                static_cast<const T&>(*right.base).value;
        }

        bool same_datum(const Datum& left, const Datum& right) {
            if (left.getType() != right.getType()) {
                return false;
            }

            switch (left.getType()) {
            case Datum_Type::D_Symbol:    return same_value<SymbolDatum>(left, right);
            case Datum_Type::D_Boolean:   return same_value<BooleanDatum>(left, right);
            case Datum_Type::D_Integer:   return same_value<IntegerDatum>(left, right);
            case Datum_Type::D_Rational:  return same_value<RationalNumberDatum>(left, right);
            case Datum_Type::D_Character: return same_value<CharacterDatum>(left, right);
            case Datum_Type::D_String:    return same_value<StringDatum>(left, right);
            case Datum_Type::D_NIL:       return true;
            case Datum_Type::D_Pair: {
                const auto& a = static_cast<const PairDatum&>(*left.base).value;
                const auto& b = static_cast<const PairDatum&>(*right.base).value;
                return same_datum(a.first, b.first) && same_datum(a.second, b.second);
            }
            default:
                return left.base == right.base;
            }
        }

        using Path = std::vector<std::size_t>;

        struct Capture {
            std::size_t depth;
            std::map<Path, Datum> values;
            std::map<Path, std::size_t> lengths;
        };

        using Bindings = std::unordered_map<std::string, Capture>;

        struct Rule {
            Datum pattern;
            Datum replacement;
            Bindings bindings;
        };

        struct Macro {
            std::unordered_set<std::string> literals;
            std::vector<Rule> rules;
        };

        const auto& pair_value(const Datum& datum)
        {
            return static_cast<const PairDatum&>(*datum.base).value;
        }

        bool is_pair(const Datum& datum)
        {
            return datum.getType() == Datum_Type::D_Pair;
        }

        constexpr std::string_view macro_prefix = "#%macro-";

        std::string_view original_name(std::string_view name)
        {
            if (name.starts_with(macro_prefix)) {
                return name.substr(name.find(':') + 1);
            }
            return name;
        }

        Datum restore_quoted_symbols(const Datum& datum)
        {
            if (const auto* name = as_symbol(datum); name && name->value.starts_with(macro_prefix)) {
                return symbol(std::string(original_name(name->value)));
            }
            if (is_pair(datum)) {
                const auto& [head, tail] = pair_value(datum);
                auto restored_head = restore_quoted_symbols(head);
                auto restored_tail = restore_quoted_symbols(tail);
                if (restored_head.base != head.base || restored_tail.base != tail.base) {
                    return Datum(std::make_shared<PairDatum>(
                        std::pair{std::move(restored_head), std::move(restored_tail)}));
                }
            }
            return datum;
        }

        using Scope = std::unordered_set<std::string>;

        void add_parameters(Scope& scope, const Datum& formals)
        {
            const Datum* remaining = &formals;
            while (is_pair(*remaining)) {
                const auto& [head, tail] = pair_value(*remaining);
                if (const auto* name = as_symbol(head)) {
                    scope.insert(name->value);
                }
                remaining = &tail;
            }
            if (const auto* name = as_symbol(*remaining)) {
                scope.insert(name->value);
            }
        }

        bool starts_ellipsis(const Datum& tail)
        {
            return is_pair(tail) && named(pair_value(tail).first, "...");
        }

        bool visit_symbols(const Datum& datum, const auto& visit)
        {
            if (const auto* name = as_symbol(datum)) {
                return visit(name->value);
            }
            return !is_pair(datum) ||
                   (visit_symbols(pair_value(datum).first, visit) &&
                    visit_symbols(pair_value(datum).second, visit));
        }

        void collect_variables(const Datum& pattern, const Macro& macro,
                               std::size_t depth, Bindings& bindings)
        {
            if (const auto* name = as_symbol(pattern)) {
                if (name->value == "...") {
                    throw SchemeException::Expander_Error("Misplaced ellipsis in pattern");
                }
                if (name->value == "_" || macro.literals.contains(name->value)) {
                    return;
                }

                const auto [it, inserted] =
                    bindings.try_emplace(name->value, Capture{depth, {}, {}});
                if (!inserted && it->second.depth != depth) {
                    throw SchemeException::Expander_Error("Inconsistent pattern variable depth");
                }
                return;
            }

            if (is_pair(pattern)) {
                const auto& [head, tail] = pair_value(pattern);
                if (starts_ellipsis(tail)) {
                    collect_variables(head, macro, depth + 1, bindings);
                    collect_variables(pair_value(tail).second, macro, depth, bindings);
                } else {
                    collect_variables(head, macro, depth, bindings);
                    collect_variables(tail, macro, depth, bindings);
                }
            }
        }

        void check_template(const Datum& datum, const Bindings& bindings, std::size_t depth)
        {
            if (const auto* name = as_symbol(datum)) {
                if (name->value == "...") {
                    throw SchemeException::Expander_Error("Misplaced ellipsis in template");
                }
                const auto it = bindings.find(name->value);
                if (it != bindings.end() && depth < it->second.depth) {
                    throw SchemeException::Expander_Error("Missing ellipsis for pattern variable");
                }
                return;
            }
            if (!is_pair(datum)) {
                return;
            }

            const auto& [head, tail] = pair_value(datum);
            if (starts_ellipsis(tail)) {
                const bool no_driver = visit_symbols(head, [&](const std::string& name) {
                    const auto it = bindings.find(name);
                    return it == bindings.end() || it->second.depth <= depth;
                });
                if (no_driver) {
                    throw SchemeException::Expander_Error("Ellipsis needs a repeated variable");
                }

                check_template(head, bindings, depth + 1);
                check_template(pair_value(tail).second, bindings, depth);
            } else {
                check_template(head, bindings, depth);
                check_template(tail, bindings, depth);
            }
        }

        struct Match {
            Datum pattern;
            Datum input;
            Path path;
        };

        bool match_patterns(std::vector<Match> pending, const Macro& macro, Bindings& bindings)
        {
            while (!pending.empty()) {
                auto [pattern, input, path] = std::move(pending.back());
                pending.pop_back();

                if (const auto* name = as_symbol(pattern)) {
                    if (name->value == "_") {
                        continue;
                    }
                    if (macro.literals.contains(name->value)) {
                        const auto* literal = as_symbol(input);
                        if (!literal || original_name(literal->value) != name->value) {
                            return false;
                        }
                    } else {
                        auto& values = bindings.at(name->value).values;
                        const auto [it, inserted] = values.try_emplace(path, input);
                        if (!inserted && !same_datum(it->second, input)) {
                            return false;
                        }
                    }
                    continue;
                }
                if (!is_pair(pattern)) {
                    if (!same_datum(pattern, input)) {
                        return false;
                    }
                    continue;
                }

                const auto& [head, tail] = pair_value(pattern);
                if (!starts_ellipsis(tail)) {
                    if (!is_pair(input)) {
                        return false;
                    }
                    const auto& [first, rest] = pair_value(input);
                    pending.push_back({tail, rest, path});
                    pending.push_back({head, first, std::move(path)});
                    continue;
                }

                // tails[n] is what remains after consuming n input elements.
                std::vector<Datum> tails{input};
                while (is_pair(tails.back())) {
                    const Datum rest = pair_value(tails.back()).second;
                    tails.push_back(rest);
                }

                const auto& suffix = pair_value(tail).second;
                for (std::size_t size = tails.size(); size > 0; --size) {
                    const std::size_t count = size - 1;
                    auto trial = bindings;
                    const bool same_lengths = visit_symbols(head, [&](const std::string& name) {
                        const auto it = trial.find(name);
                        if (it == trial.end()) {
                            return true;
                        }
                        const auto [length, inserted] = it->second.lengths.try_emplace(path, count);
                        return inserted || length->second == count;
                    });
                    if (!same_lengths) {
                        continue;
                    }

                    // A later pattern can rule out an otherwise valid split.
                    auto remaining = pending;
                    remaining.push_back({suffix, tails[count], path});
                    Path child = path;
                    child.push_back(0);
                    for (std::size_t i = count; i > 0; --i) {
                        child.back() = i - 1;
                        remaining.push_back({head, pair_value(tails[i - 1]).first, child});
                    }

                    if (match_patterns(std::move(remaining), macro, trial)) {
                        bindings = std::move(trial);
                        return true;
                    }
                }
                return false;
            }
            return true;
        }

        std::size_t repeat_count(const Datum& datum, const Bindings& bindings, const Path& path)
        {
            std::optional<std::size_t> count;
            visit_symbols(datum, [&](const std::string& name) {
                const auto it = bindings.find(name);
                if (it == bindings.end() || it->second.depth <= path.size()) {
                    return true;
                }

                const auto length = it->second.lengths.at(path);
                if (count && *count != length) {
                    throw SchemeException::Expander_Error("Mismatched ellipsis lengths");
                }
                count = length;
                return true;
            });
            return count.value();
        }

        Datum substitute(const Datum& datum, const Bindings& bindings, const Path& path,
                         const std::string& prefix)
        {
            if (const auto* name = as_symbol(datum)) {
                const auto it = bindings.find(name->value);
                if (it != bindings.end()) {
                    const auto& capture = it->second;
                    const Path indices(path.begin(), path.begin() + capture.depth);
                    return capture.values.at(indices);
                }
                return symbol(prefix + name->value);
            }
            if (!is_pair(datum)) {
                return datum;
            }

            const auto& [head, tail] = pair_value(datum);
            if (!starts_ellipsis(tail)) {
                return Datum(std::make_shared<PairDatum>(
                    std::pair{substitute(head, bindings, path, prefix),
                              substitute(tail, bindings, path, prefix)}));
            }

            const auto count = repeat_count(head, bindings, path);
            Datum result = substitute(pair_value(tail).second, bindings, path, prefix);
            Path child = path;
            child.push_back(0);
            for (std::size_t i = count; i > 0; --i) {
                child.back() = i - 1;
                result = Datum(std::make_shared<PairDatum>(
                    std::pair{substitute(head, bindings, child, prefix), std::move(result)}));
            }
            return result;
        }

    }
    struct Expander::Impl {
        std::size_t next_temp = 0;

        std::unordered_map<std::string, Macro> macros;
        std::unordered_set<std::string> aliases;
        bool seen_expression = false;
        std::size_t macro_depth = 0;

        void define_macro(const Datum& datum)
        {
            if (seen_expression) {
                throw SchemeException::Expander_Error(
                    "define-syntax must appear before ordinary expressions");
            }

            const auto form = unpack_list(datum);
            if (form.size() != 3 || !as_symbol(form[1])) {
                throw SchemeException::Expander_Error("Invalid define-syntax");
            }

            const auto spec = unpack_list(form[2]);
            if (spec.size() < 3 || !named(spec[0], "syntax-rules")) {
                throw SchemeException::Expander_Error(
                    "Expected syntax-rules with at least one rule");
            }

            Macro macro;
            for (const auto& literal : unpack_list(spec[1])) {
                const auto* name = as_symbol(literal);
                if (!name || name->value == "_" || name->value == "...") {
                    throw SchemeException::Expander_Error("Invalid syntax-rules literal");
                }
                macro.literals.insert(name->value);
            }

            for (std::size_t i = 2; i < spec.size(); ++i) {
                const auto rule = unpack_list(spec[i]);
                if (rule.size() != 2 || rule[0].getType() != Datum_Type::D_Pair) {
                    throw SchemeException::Expander_Error("Expected a pattern and a template");
                }

                const auto& pattern = static_cast<const PairDatum&>(*rule[0].base).value;
                if (!as_symbol(pattern.first) || named(pattern.first, "...")) {
                    throw SchemeException::Expander_Error(
                        "Expected an identifier at the start of a pattern");
                }

                Bindings bindings;
                collect_variables(pattern.second, macro, 0, bindings);
                check_template(rule[1], bindings, 0);
                macro.rules.push_back({pattern.second, rule[1], std::move(bindings)});
            }

            macros.insert_or_assign(as_symbol(form[1])->value, std::move(macro));
        }

        Datum expand_macro(const Macro& macro, const Datum& arguments, const Scope& scope)
        {
            for (const auto& rule : macro.rules) {
                auto bindings = rule.bindings;
                if (match_patterns({{rule.pattern, arguments, {}}}, macro, bindings)) {
                    if (macro_depth == 512) {
                        throw SchemeException::Expander_Error("Macro expansion nested too deeply");
                    }

                    ++macro_depth;
                    const auto prefix = std::string(macro_prefix) +
                                        std::to_string(next_temp++) + ":";
                    auto result = expand(substitute(rule.replacement, bindings, {}, prefix), scope);
                    --macro_depth;
                    return result;
                }
            }

            throw SchemeException::Expander_Error("No matching macro rule");
        }

        Datum expand_logic(const std::vector<Datum>& form, bool is_and) {
            if (form.size() == 1) {
                return boolean(is_and);
            }

            Datum result = form.back();
            for (std::size_t i = form.size() - 1; i > 1; --i) {
                const auto& test = form[i - 1];

                if (is_and) {
                    result = make_list({
                        symbol("if"), test, result, boolean(false)
                    });
                } else {
                    const auto temp = symbol("#%or-" + std::to_string(next_temp++));
                    const auto branch = make_list({
                        symbol("if"), temp, temp, result
                    });
                    const auto lambda = make_list({
                        symbol("lambda"), make_list({temp}), branch
                    });
                    result = make_list({lambda, test});
                }
            }
            return result;
        }

        Datum expand_let(const std::vector<Datum>& form, bool recursive, const Scope& scope) {
            if (form.size() < 3) {
                throw SchemeException::Expander_Error(
                    "let and letrec need bindings and a body");
            }

            struct Binding {
                Datum name;
                Datum initializer;
            };

            std::vector<Binding> bindings;
            Scope names;
            for (const auto& binding : unpack_list(form[1])) {
                const auto parts = unpack_list(binding);
                if (parts.size() != 2 || !as_symbol(parts[0])) {
                    throw SchemeException::Expander_Error(
                        "Expected a binding of the form (name initializer)");
                }

                const auto& name = as_symbol(parts[0])->value;
                if (!names.insert(name).second) {
                    throw SchemeException::Expander_Error("Duplicate binding: " + name);
                }
                bindings.push_back({parts[0], parts[1]});
            }

            Scope local_scope = scope;
            local_scope.insert(names.begin(), names.end());
            std::vector<Datum> parameters;
            std::vector<Datum> arguments;
            std::vector<Datum> body;

            for (const auto& binding : bindings) {
                const auto initializer = expand(binding.initializer, recursive ? local_scope : scope);
                parameters.push_back(binding.name);

                if (recursive) {
                    arguments.push_back(boolean(false));
                    body.push_back(make_list({symbol("set!"), binding.name, initializer}));
                } else {
                    arguments.push_back(initializer);
                }
            }

            for (std::size_t i = 2; i < form.size(); ++i) {
                body.push_back(expand(form[i], local_scope));
            }

            std::vector<Datum> lambda{symbol("lambda"), make_list(parameters)};
            lambda.insert(lambda.end(), body.begin(), body.end());

            std::vector<Datum> call{make_list(lambda)};
            call.insert(call.end(), arguments.begin(), arguments.end());
            return make_list(call);
        }

        Datum expand_cond(const std::vector<Datum>& form, const Scope& scope) {
            Datum result = make_list({symbol("if"), boolean(false), boolean(false)});

            for (std::size_t i = form.size(); i > 1; --i) {
                const auto clause = unpack_list(form[i - 1]);
                if (clause.empty()) {
                    throw SchemeException::Expander_Error("Empty cond clause");
                }

                const auto* head = as_symbol(clause[0]);
                const bool is_else = head && !scope.contains(head->value) &&
                                     original_name(head->value) == "else";
                const auto* marker = clause.size() > 1 ? as_symbol(clause[1]) : nullptr;
                const bool is_arrow = marker && !scope.contains(marker->value) &&
                                      original_name(marker->value) == "=>";

                if (is_else && (i != form.size() || clause.size() == 1 || is_arrow)) {
                    throw SchemeException::Expander_Error("Invalid cond else clause");
                }
                if (is_arrow && clause.size() != 3) {
                    throw SchemeException::Expander_Error("cond => needs one receiver");
                }

                if (clause.size() == 1 || is_arrow) {
                    const auto test = expand(clause[0], scope);
                    const auto temp = symbol("#%cond-" + std::to_string(next_temp++));
                    const auto success = is_arrow
                        ? make_list({expand(clause[2], scope), temp})
                        : temp;

                    const auto branch = make_list({symbol("if"), temp, success, result});
                    const auto lambda = make_list({
                        symbol("lambda"), make_list({temp}), branch
                    });
                    result = make_list({lambda, test});
                    continue;
                }

                std::vector<Datum> body{symbol("begin")};
                for (std::size_t j = 1; j < clause.size(); ++j) {
                    body.push_back(expand(clause[j], scope));
                }

                const auto success = make_list(body);
                if (is_else) {
                    result = success;
                } else {
                    result = make_list({symbol("if"), expand(clause[0], scope), success, result});
                }
            }

            return result;
        }

        Datum expand(const Datum& datum, const Scope& scope = {}) {
            if (!is_pair(datum)) {
                return datum;
            }

            const auto& call = pair_value(datum);
            std::string name;
            if (const auto* head = as_symbol(call.first)) {
                const auto& spelling = head->value;
                // The Analyzer treats these unmarked names as core syntax.
                const bool core_keyword = spelling == "quote" || spelling == "lambda" ||
                                          spelling == "if" || spelling == "begin" ||
                                          spelling == "define" || spelling == "set!";
                if (core_keyword || !scope.contains(spelling)) {
                    name = original_name(spelling);
                }
            }

            if (name == "quote") {
                return macro_depth > 0 ? restore_quoted_symbols(datum) : datum;
            }
            if (name == "define-syntax") {
                throw SchemeException::Expander_Error("define-syntax must be at top level");
            }
            if (auto macro = macros.find(name); macro != macros.end()) {
                return expand_macro(macro->second, call.second, scope);
            }

            auto form = unpack_list(datum);
            if (name == "let" || name == "letrec") {
                return expand_let(form, name == "letrec", scope);
            }
            if (name == "cond") {
                return expand_cond(form, scope);
            }

            if (name == "lambda" || name == "define" || name == "set!") {
                form.front() = symbol(name);
                Scope body_scope = scope;
                if (form.size() > 1 && name == "lambda") {
                    add_parameters(body_scope, form[1]);
                } else if (form.size() > 1 && name == "define" && is_pair(form[1])) {
                    add_parameters(body_scope, pair_value(form[1]).second);
                }
                for (std::size_t i = 2; i < form.size(); ++i) {
                    form[i] = expand(form[i], body_scope);
                }
            } else {
                const bool special_form = name == "if" || name == "begin" ||
                                          name == "and" || name == "or";
                if (special_form) {
                    form.front() = symbol(name);
                }
                for (std::size_t i = special_form ? 1 : 0; i < form.size(); ++i) {
                    form[i] = expand(form[i], scope);
                }
            }

            if (name == "and" || name == "or") {
                return expand_logic(form, name == "and");
            }
            return make_list(form);
        }

    };

    Expander::Expander() : impl_(std::make_unique<Impl>()) {}
    Expander::~Expander() = default;
    Expander::Expander(Expander&&) noexcept = default;
    Expander& Expander::operator=(Expander&&) noexcept = default;

    std::optional<Datum_Utility::Datum>
    Expander::expand_top_level(const Datum_Utility::Datum& datum)
    {
        impl_->aliases.clear();
        if (datum.getType() == Datum_Type::D_Pair) {
            const auto& form = static_cast<const PairDatum&>(*datum.base).value;
            if (named(form.first, "define-syntax")) {
                impl_->define_macro(datum);
                return std::nullopt;
            }
        }

        impl_->seen_expression = true;
        impl_->macro_depth = 0;
        auto expanded = impl_->expand(datum);
        visit_symbols(expanded, [&](const std::string& name) {
            if (name.starts_with(macro_prefix)) {
                impl_->aliases.insert(name);
            }
            return true;
        });
        return expanded;
    }

    void Expander::register_aliases(Frame::CompileEnv& env) const
    {
        auto* root = &env;
        while (root->parent) {
            root = root->parent;
        }
        // The Analyzer resolves these names into slots before the next expansion.
        std::erase_if(root->introduced_aliases, [](const auto& alias) {
            return alias.first.starts_with(macro_prefix);
        });
        for (const auto& name : impl_->aliases) {
            root->add_alias(name, std::string(original_name(name)));
        }
    }
}
