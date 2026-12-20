#include "Expander.h"
#include "Exception.h"

#include <cstddef>
#include <string>
#include <utility>
#include <vector>
#include <unordered_set>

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

    }
    struct Expander::Impl {
        std::size_t next_temp = 0;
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

        Datum expand_let(const std::vector<Datum>& form, bool recursive) {
            if (form.size() < 3) {
                throw SchemeException::Expander_Error(
                    "let and letrec need bindings and a body");
            }

            std::vector<Datum> parameters;
            std::vector<Datum> arguments;
            std::vector<Datum> body;
            std::unordered_set<std::string> names;

            for (const auto& binding : unpack_list(form[1])) {
                const auto parts = unpack_list(binding);
                if (parts.size() != 2 || parts[0].getType() != Datum_Type::D_Symbol) {
                    throw SchemeException::Expander_Error(
                        "Expected a binding of the form (name initializer)");
                }

                const auto name = std::static_pointer_cast<SymbolDatum>(parts[0].base);
                if (!names.insert(name->value).second) {
                    throw SchemeException::Expander_Error("Duplicate binding: " + name->value);
                }

                const auto initializer = expand(parts[1]);
                parameters.push_back(parts[0]);

                if (recursive) {
                    arguments.push_back(boolean(false));
                    body.push_back(make_list({symbol("set!"), parts[0], initializer}));
                } else {
                    arguments.push_back(initializer);
                }
            }

            for (std::size_t i = 2; i < form.size(); ++i) {
                body.push_back(expand(form[i]));
            }

            std::vector<Datum> lambda{symbol("lambda"), make_list(parameters)};
            lambda.insert(lambda.end(), body.begin(), body.end());

            std::vector<Datum> call{make_list(lambda)};
            call.insert(call.end(), arguments.begin(), arguments.end());
            return make_list(call);
        }

        Datum expand_cond(const std::vector<Datum>& form) {
            Datum result = make_list({symbol("if"), boolean(false), boolean(false)});

            for (std::size_t i = form.size(); i > 1; --i) {
                const auto clause = unpack_list(form[i - 1]);
                if (clause.empty()) {
                    throw SchemeException::Expander_Error("Empty cond clause");
                }

                const auto head = std::dynamic_pointer_cast<SymbolDatum>(clause[0].base);
                const bool is_else = head && head->value == "else";
                const auto marker = clause.size() > 1
                    ? std::dynamic_pointer_cast<SymbolDatum>(clause[1].base)
                    : nullptr;
                const bool is_arrow = marker && marker->value == "=>";

                if (is_else && (i != form.size() || clause.size() == 1 || is_arrow)) {
                    throw SchemeException::Expander_Error("Invalid cond else clause");
                }
                if (is_arrow && clause.size() != 3) {
                    throw SchemeException::Expander_Error("cond => needs one receiver");
                }

                if (clause.size() == 1 || is_arrow) {
                    const auto test = expand(clause[0]);
                    const auto temp = symbol("#%cond-" + std::to_string(next_temp++));
                    const auto success = is_arrow
                        ? make_list({expand(clause[2]), temp})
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
                    body.push_back(expand(clause[j]));
                }

                const auto success = make_list(body);
                if (is_else) {
                    result = success;
                } else {
                    result = make_list({symbol("if"), expand(clause[0]), success, result});
                }
            }

            return result;
        }

        Datum expand(const Datum& datum) {
            if (datum.getType() != Datum_Type::D_Pair) {
                return datum;
            }

            auto form = unpack_list(datum);
            const auto head = std::dynamic_pointer_cast<SymbolDatum>(form.front().base);
            const std::string name = head ? head->value : "";

            if (name == "quote") {
                return datum;
            }
            if (name == "let" || name == "letrec") {
                return expand_let(form, name == "letrec");
            }
            if (name == "cond") {
                return expand_cond(form);
            }
            std::size_t first_expression = 0;
            if (name == "lambda" || name == "define" || name == "set!") {
                first_expression = 2;
            } else if (name == "if" || name == "begin" ||
                       name == "and" || name == "or") {
                first_expression = 1;
            }

            for (std::size_t i = first_expression; i < form.size(); ++i) {
                form[i] = expand(form[i]);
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
        return impl_->expand(datum);
    }

    void Expander::register_aliases(Frame::CompileEnv&) const
    {
        // TODO Expander: register definition-site aliases from impl_ in the compile environment.
    }
}
