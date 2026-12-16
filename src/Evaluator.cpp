#include "Evaluator.h"
#include "Analyzer.h"
#include "Exception.h"

#include <cstddef>
#include <ostream>
#include <stdexcept>
#include <utility>

namespace {
    [[noreturn]] void evaluation_not_implemented()
    {
        throw std::logic_error("TODO Evaluation: evaluator is not implemented");
    }
}

namespace Evaluator {
    Datum result_value(EvalResult result) {
        if (auto* value = std::get_if<Datum>(&result.result)) {
            return std::move(*value);
        }
        throw SchemeException::Evaluator_Error("Unexpected tail call");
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
        return EvalResult(evaluate(*body.back(), *call_env));
    }

    Datum evaluate(const ASTNodeBase& node, Env& env, bool tail_position)
    {
        return result_value(node.eval(env, tail_position));
    }

    Datum apply(const Datum& callable, const std::vector<Datum>& arguments, Env& env)
    {
        const auto procedure = std::dynamic_pointer_cast<ProcedureDatum>(callable.base);
        if (!procedure) {
            throw SchemeException::Unexpected_Type("Call target is not a procedure");
        }
        return result_value(procedure->apply(arguments, env));
    }

    std::shared_ptr<Env> make_global_environment(CompileEnv&)
    {
        return std::make_shared<Env>();
    }
}
