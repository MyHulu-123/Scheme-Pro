#include "Expander.h"
#include "Exception.h"

#include <cstddef>
#include <string>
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
