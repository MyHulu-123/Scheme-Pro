#include "Evaluator.h"
#include "Analyzer.h"
#include "Exception.h"

#include <cstddef>
#include <ostream>
#include <stdexcept>
#include <utility>

#include <cstdint>
#include <iostream>
#include <limits>
#include <numeric>


namespace Evaluator {

    namespace {
        using Arguments = std::vector<Datum>;
        using Wide = std::int64_t;

        struct Fraction
        {
            Wide numerator;
            Wide denominator;
        };

        constexpr Wide wide_max = std::numeric_limits<Wide>::max();
        
        Wide checked_add(Wide a, Wide b) {
            if ((b > 0 && a > wide_max - b) ||
                (b < 0 && a < -wide_max - b)) {
                throw SchemeException::Evaluator_Error("Numeric intermediate out of range");
            }
            return a + b;
        }

        Wide checked_multiply(Wide a, Wide b) {
            const Wide magnitude_a = a < 0 ? -a : a;
            const Wide magnitude_b = b < 0 ? -b : b;
            if (magnitude_b != 0 && magnitude_a > wide_max / magnitude_b) {
                throw SchemeException::Evaluator_Error("Numeric intermediate out of range");
            }
            return a * b;
        }

        Fraction normalize(Wide numerator, Wide denominator) {
            if (denominator == 0) {
                throw SchemeException::Evaluator_Error("Division by zero");
            }
            if (denominator < 0) {
                numerator = -numerator;
                denominator = -denominator;
            }
            const Wide divisor = std::gcd(numerator, denominator);
            return {numerator / divisor, denominator / divisor};
        }

        template<class T>
        const auto& datum_value(const Datum& datum) {
            return static_cast<const T&>(*datum.base).value;
        }

        bool is_number(const Datum& datum) {
            const auto type = datum.getType();
            return type == Datum_Type::D_Integer || type == Datum_Type::D_Rational;
        }

        Fraction as_fraction(const Datum& datum) {
            if (datum.getType() == Datum_Type::D_Integer) {
                return {datum_value<IntegerDatum>(datum), 1};
            }
            if (datum.getType() == Datum_Type::D_Rational) {
                const auto [numerator, denominator] = datum_value<RationalNumberDatum>(datum);
                return normalize(numerator, denominator);
            }
            throw SchemeException::Unexpected_Type("Expected a number");
        }

        Datum make_number(Fraction value) {
            if (value.numerator < std::numeric_limits<int>::min() ||
                value.numerator > std::numeric_limits<int>::max() ||
                value.denominator > std::numeric_limits<int>::max()) {
                throw SchemeException::Evaluator_Error("Numeric result out of range");
            }

            const int numerator = static_cast<int>(value.numerator);
            if (value.denominator == 1) {
                return Datum(std::make_shared<IntegerDatum>(numerator));
            }
            return Datum(std::make_shared<RationalNumberDatum>(
                std::pair{numerator, static_cast<int>(value.denominator)}));
        }

        Fraction add_fractions(Fraction a, Fraction b) {
            const auto common = std::gcd(a.denominator, b.denominator);
            const auto left = checked_multiply(a.numerator, b.denominator / common);
            const auto right = checked_multiply(b.numerator, a.denominator / common);
            return normalize(checked_add(left, right),
                            checked_multiply(a.denominator / common, b.denominator));
        }

        Fraction multiply_fractions(Fraction a, Fraction b) {
            const auto left = std::gcd(a.numerator, b.denominator);
            const auto right = std::gcd(b.numerator, a.denominator);
            return normalize(checked_multiply(a.numerator / left, b.numerator / right),
                            checked_multiply(a.denominator / right, b.denominator / left));
        }

        enum class Arithmetic { add, subtract, multiply, divide };

        Datum arithmetic(const Arguments& arguments, Arithmetic operation) {
            Fraction result{0, 1};
            if (operation == Arithmetic::multiply || operation == Arithmetic::divide) {
                result = {1, 1};
            }

            std::size_t first = 0;
            if (operation == Arithmetic::subtract || operation == Arithmetic::divide) {
                if (arguments.empty()) {
                    throw SchemeException::Evaluator_Error("Expected at least one argument");
                }
                if (arguments.size() > 1) {
                    result = as_fraction(arguments.front());
                    first = 1;
                }
            }

            for (std::size_t i = first; i < arguments.size(); ++i) {
                const auto operand = as_fraction(arguments[i]);
                switch (operation) {
                case Arithmetic::add:
                    result = add_fractions(result, operand);
                    break;
                case Arithmetic::subtract:
                    result = add_fractions(result, {-operand.numerator, operand.denominator});
                    break;
                case Arithmetic::multiply:
                    result = multiply_fractions(result, operand);
                    break;
                case Arithmetic::divide:
                    result = multiply_fractions(
                        result, normalize(operand.denominator, operand.numerator));
                    break;
                }
            }
            return make_number(result);
        }

        Datum make_boolean(bool value) {
            return Datum(std::make_shared<BooleanDatum>(value));
        }

        bool equal_values(const Datum& a, const Datum& b) {
            if (a.getType() != b.getType()) return false;

            switch (a.getType()) {
            case Datum_Type::D_Integer:
                return datum_value<IntegerDatum>(a) == datum_value<IntegerDatum>(b);
            case Datum_Type::D_Boolean:
                return datum_value<BooleanDatum>(a) == datum_value<BooleanDatum>(b);
            case Datum_Type::D_Symbol:
                return datum_value<SymbolDatum>(a) == datum_value<SymbolDatum>(b);
            default:
                return a.base == b.base;
            }
        }

        bool equal_structure(const Datum& a, const Datum& b) {
            if (is_number(a) && is_number(b)) {
                const auto left = as_fraction(a);
                const auto right = as_fraction(b);
                return left.numerator == right.numerator && left.denominator == right.denominator;
            }
            if (a.getType() != b.getType()) return false;

            switch (a.getType()) {
            case Datum_Type::D_String:
                return datum_value<StringDatum>(a) == datum_value<StringDatum>(b);
            case Datum_Type::D_Character:
                return datum_value<CharacterDatum>(a) == datum_value<CharacterDatum>(b);
            case Datum_Type::D_Pair: {
                const auto& [a_head, a_tail] = datum_value<PairDatum>(a);
                const auto& [b_head, b_tail] = datum_value<PairDatum>(b);
                return equal_structure(a_head, b_head) && equal_structure(a_tail, b_tail);
            }
            default:
                return equal_values(a, b);
            }
        }

        const auto& expect_pair(const Datum& datum) {
            if (datum.getType() != Datum_Type::D_Pair) {
                throw SchemeException::Unexpected_Type("Expected a pair");
            }
            return datum_value<PairDatum>(datum);
        }

        Datum make_pair(Datum head, Datum tail) {
            return Datum(std::make_shared<PairDatum>(
                std::pair{std::move(head), std::move(tail)}));
        }

        bool is_list(Datum datum) {
            while (datum.getType() == Datum_Type::D_Pair) {
                const Datum tail = datum_value<PairDatum>(datum).second;
                datum = tail;
            }
            return datum.getType() == Datum_Type::D_NIL;
        }

        EvalResult invoke_procedure(const Datum& callable, const Arguments& arguments, Env& env)
        {
            const auto procedure = std::dynamic_pointer_cast<ProcedureDatum>(callable.base);
            if (!procedure) {
                throw SchemeException::Unexpected_Type("Call target is not a procedure");
            }
            return procedure->apply(arguments, env);
        }

        Datum result_value(EvalResult result)
        {
            while (auto* pending = std::get_if<TailCall>(&result.result)) {
                auto call = std::move(*pending);
                if (!call.environment) {
                    throw SchemeException::Evaluator_Error("Missing tail call environment");
                }
                result = invoke_procedure(call.procedure, call.arguments, *call.environment);
            }
            return std::get<Datum>(std::move(result.result));
        }
    }

    EvalResult::EvalResult(Datum value) : result(std::move(value)) {}
    EvalResult::EvalResult(TailCall call) : result(std::move(call)) {}
    EvalResult EvalResult::tail_call(Datum procedure, std::vector<Datum> arguments,
                                     std::shared_ptr<Env> environment)
    {
        return TailCall{std::move(procedure), std::move(arguments), std::move(environment)};
    }

    ProcedureDatum::ProcedureDatum(Datum_Type type) : DatumBase(type) {}
    void ProcedureDatum::write(std::ostream& output) const { output << "#<procedure>"; }

    PrimitiveProcedure::PrimitiveProcedure(
        std::string name, std::function<Datum(const std::vector<Datum>&)> function)
        : ProcedureDatum(Datum_Type::D_Primitive), name(std::move(name)),
          function(std::move(function)) {}
    EvalResult PrimitiveProcedure::apply(const std::vector<Datum>& arguments, Env&) const
    {
        return EvalResult(function(arguments));
    }

    ClosureProcedure::ClosureProcedure(std::vector<std::string> parameters,
                                       std::optional<std::string> rest_parameter,
                                       std::vector<ASTNode> body,
                                       std::shared_ptr<Env> captured_environment)
        : ProcedureDatum(Datum_Type::D_Closure), parameters(std::move(parameters)),
          rest_parameter(std::move(rest_parameter)), body(std::move(body)),
          captured_environment(std::move(captured_environment)) {}
    EvalResult ClosureProcedure::apply(const std::vector<Datum>& arguments, Env&) const
    {
        const std::size_t fixed_count = parameters.size();
        if (arguments.size() < fixed_count ||
            (!rest_parameter && arguments.size() > fixed_count)) {
                throw SchemeException::Evaluator_Error("Wrong number of arguments");
        }
        if (body.empty()) {
            throw SchemeException::Evaluator_Error("Closure has an empty body");
        }

        auto call_env = std::make_shared<Env>(captured_environment);
        for (std::size_t i = 0; i < fixed_count; ++i) {
            call_env->add(arguments[i]);
        }

        if (rest_parameter) {
            Datum rest = NilAccessor::nil_datum();
            for (std::size_t i = arguments.size(); i > fixed_count; i--) {
                rest = Datum(std::make_shared<PairDatum>(std::pair{arguments[i - 1], std::move(rest)}));
            }
            call_env->add(std::move(rest));
        }

        for (std::size_t i = 0; i + 1 < body.size(); ++i) {
            evaluate(*body[i], *call_env);
        }
        return body.back()->eval(*call_env, true);
    }

    Datum evaluate(const ASTNodeBase& node, Env& env, bool tail_position)
    {
        return result_value(node.eval(env, tail_position));
    }

    Datum apply(const Datum& callable, const std::vector<Datum>& arguments, Env& env)
    {
        return result_value(invoke_procedure(callable, arguments, env));
    }

    std::shared_ptr<Env> make_global_environment(CompileEnv& compile_env)
    {
        if (!compile_env.is_global() || !compile_env.local_vars.empty()) {
            throw SchemeException::Evaluator_Error("Expected an empty global compile environment");
        }

        CompileEnv names;
        auto env = std::make_shared<Env>();

        const auto bind = [&](const char* name, auto function) {
            auto procedure = std::make_shared<PrimitiveProcedure>(name, std::move(function));
            names.add(name);
            env->add(Datum(std::move(procedure)));
        };

        const auto bind_arithmetic = [&](const char* name, Arithmetic operation) {
            bind(name, [operation](const Arguments& arguments) {
                return arithmetic(arguments, operation);
            });
        };

        const auto bind_comparison = [&](const char* name, auto compare) {
            bind(name, [compare](const Arguments& arguments) {
                if (arguments.size() < 2) {
                    throw SchemeException::Evaluator_Error("Expected at least two numbers");
                }

                auto previous = as_fraction(arguments.front());
                bool matches = true;
                for (std::size_t i = 1; i < arguments.size(); ++i) {
                    const auto current = as_fraction(arguments[i]);
                    const bool adjacent = compare(previous.numerator * current.denominator,
                                                current.numerator * previous.denominator);
                    matches = matches && adjacent;
                    previous = current;
                }
                return make_boolean(matches);
            });
        };

        const auto bind_fixed = [&](const char* name, std::size_t count, auto function) {
            bind(name, [name, count, function](const Arguments& arguments) {
                if (arguments.size() != count) {
                    throw SchemeException::Evaluator_Error(
                        std::string(name) + " expects " + std::to_string(count) + " argument(s)");
                }
                return function(arguments);
            });
        };

        const auto bind_predicate = [&](const char* name, auto predicate) {
            bind_fixed(name, 1, [predicate](const Arguments& arguments) {
                return make_boolean(predicate(arguments.front()));
            });
        };

        bind_arithmetic("+", Arithmetic::add);
        bind_arithmetic("-", Arithmetic::subtract);
        bind_arithmetic("*", Arithmetic::multiply);
        bind_arithmetic("/", Arithmetic::divide);

        bind_comparison("=", std::equal_to<>{});
        bind_comparison("<", std::less<>{});
        bind_comparison(">", std::greater<>{});
        bind_comparison("<=", std::less_equal<>{});
        bind_comparison(">=", std::greater_equal<>{});

        bind_fixed("cons", 2, [](const Arguments& a) {
            return make_pair(a[0], a[1]);
        });
        bind_fixed("car", 1, [](const Arguments& a) {
            return expect_pair(a[0]).first;
        });
        bind_fixed("cdr", 1, [](const Arguments& a) {
            return expect_pair(a[0]).second;
        });
        bind("list", [](const Arguments& a) {
            Datum result = NilAccessor::nil_datum();
            for (auto it = a.rbegin(); it != a.rend(); ++it) {
                result = make_pair(*it, std::move(result));
            }
            return result;
        });

        bind_predicate("null?", [](const Datum& value) {
            return value.getType() == Datum_Type::D_NIL;
        });
        bind_predicate("pair?", [](const Datum& value) {
            return value.getType() == Datum_Type::D_Pair;
        });
        bind_predicate("list?", is_list);
        bind_predicate("not", [](const Datum& value) {
            return value.getType() == Datum_Type::D_Boolean &&
                !datum_value<BooleanDatum>(value);
        });
        bind_predicate("boolean?", [](const Datum& value) {
            return value.getType() == Datum_Type::D_Boolean;
        });
        bind_predicate("number?", is_number);
        bind_predicate("symbol?", [](const Datum& value) {
            return value.getType() == Datum_Type::D_Symbol;
        });

        bind_fixed("eq?", 2, [](const Arguments& a) {
            return make_boolean(equal_values(a[0], a[1]));
        });
        bind_fixed("equal?", 2, [](const Arguments& a) {
            return make_boolean(equal_structure(a[0], a[1]));
        });
        bind_fixed("write", 1, [](const Arguments& a) {
            a[0].base->write(std::cout);
            return Datum(std::make_shared<VoidDatum>());
        });
        bind_fixed("newline", 0, [](const Arguments&) {
            std::cout.put('\n');
            return Datum(std::make_shared<VoidDatum>());
        });

        compile_env.local_vars.swap(names.local_vars);
        return env;
    }
}
