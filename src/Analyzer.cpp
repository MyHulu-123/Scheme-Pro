#include "Analyzer.h"
#include "Exception.h"

#include <algorithm>
#include <optional>
#include <span>
#include <unordered_set>
#include <utility>
#include <vector>

namespace AST {
    ASTNode::ASTNode(ASTNodeBase* value) : root(value) {}
    ASTNode::ASTNode(std::shared_ptr<ASTNodeBase> value) : root(std::move(value)) {}
    ASTNodeBase* ASTNode::operator->() const { return root.get(); }
    ASTNodeBase& ASTNode::operator*() const { return *root; }
    ASTNodeBase* ASTNode::get() const { return root.get(); }
}

namespace {
    using namespace Datum_Utility;
    using namespace AST;
    using SchemeException::Analyzer_Error;
    using SchemeException::Incorrect_Form;

    struct LiteralNode : ASTNodeBase {
        explicit LiteralNode(Datum value) : value(std::move(value)) {}

        Evaluator::EvalResult eval(Frame::Env&, bool) const override {
            return value;
        }
    private:
        Datum value;
    };

    struct IfNode : ASTNodeBase {
        IfNode(ASTNode test, ASTNode yes, std::optional<ASTNode> no)
            : test(std::move(test)), yes(std::move(yes)), no(std::move(no)) {}

        Evaluator::EvalResult eval(Frame::Env& env, bool tail_position) const override {
            const auto condition = Evaluator::evaluate(*test, env);
            if (condition.getType() != Datum_Type::D_Boolean ||
                static_cast<const BooleanDatum&>(*condition.base).value) {
                return yes->eval(env, tail_position);
            }
            if (no) {
                return (*no)->eval(env, tail_position);
            }
            return Datum(std::make_shared<VoidDatum>());
        }

    private:
        ASTNode test;
        ASTNode yes;
        std::optional<ASTNode> no;
    };

    struct BeginNode : ASTNodeBase {
        explicit BeginNode(std::vector<ASTNode> expressions) : expressions(std::move(expressions)) {}

        Evaluator::EvalResult eval(Frame::Env& env, bool tail_position) const override {
            for (std::size_t i = 0; i + 1 < expressions.size(); ++i) {
                Evaluator::evaluate(*expressions[i], env);
            }
            return expressions.back()->eval(env, tail_position);
        }

    private:
        std::vector<ASTNode> expressions;
    };

    struct SetNode : ASTNodeBase {
        SetNode(std::pair<int, int> address, ASTNode expression)
            : address(address), expression(std::move(expression)) {}

        Evaluator::EvalResult eval(Frame::Env& env, bool) const override {
            const auto [depth, slot] = address;
            auto value = Evaluator::evaluate(*expression, env);
            env.set(depth, slot, std::move(value));
            return Datum(std::make_shared<VoidDatum>());
        }
    private:
        std::pair<int, int> address;
        ASTNode expression;
    };

    struct VariableNode : ASTNodeBase {
        explicit VariableNode(std::pair<int, int> address) : address(address) {}

        Evaluator::EvalResult eval(Frame::Env& env, bool) const override {
            const auto [depth, slot] = address;
            return env.get(depth, slot);
        }
    private:
        std::pair<int, int> address;
    };

    struct DefineNode : ASTNodeBase {
        explicit DefineNode(ASTNode initializer) : initializer(std::move(initializer)) {}

        Evaluator::EvalResult eval(Frame::Env& env, bool) const override {
            env.add(Evaluator::evaluate(*initializer, env));
            return Datum(std::make_shared<VoidDatum>());
        }
    private:
        ASTNode initializer;
    };

    struct LambdaNode : ASTNodeBase {
        LambdaNode(std::vector<std::string> parameters, std::optional<std::string> rest_parameter,
                   std::vector<ASTNode> body)
            : parameters(std::move(parameters)), rest_parameter(std::move(rest_parameter)),
              body(std::move(body)) {}

        Evaluator::EvalResult eval(Frame::Env& env, bool) const override {
            return Datum(std::make_shared<Evaluator::ClosureProcedure>(
                parameters, rest_parameter, body, env.shared_from_this()));
        }
    private:
        std::vector<std::string> parameters;
        std::optional<std::string> rest_parameter;
        std::vector<ASTNode> body;
    };

    struct CallNode : ASTNodeBase {
        CallNode(ASTNode procedure, std::vector<ASTNode> operands)
            : procedure(std::move(procedure)), operands(std::move(operands)) {}

        Evaluator::EvalResult eval(Frame::Env& env, bool tail_position) const override {
            auto callable = Evaluator::evaluate(*procedure, env);
            std::vector<Datum> arguments;
            arguments.reserve(operands.size());
            for (const auto& operand : operands) {
                arguments.push_back(Evaluator::evaluate(*operand, env));
            }
            if (tail_position) {
                if (auto environment = env.weak_from_this().lock()) {
                    return Evaluator::EvalResult::tail_call(
                        std::move(callable), std::move(arguments), std::move(environment));
                }
            }
            return Evaluator::apply(callable, arguments, env);
        }
    private:
        ASTNode procedure;
        std::vector<ASTNode> operands;
    };

    std::pair<int, int> resolve_variable(const SymbolDatum& symbol, const Frame::CompileEnv& env) {
        const auto address = env.resolve(symbol.value);
        if (address.first < 0) {
            throw Analyzer_Error("Unbound variable: " + symbol.value);
        }
        return address;
    }

    std::vector<Datum> unpack_list(Datum cursor) {
        std::vector<Datum> items;
        while (cursor.getType() == Datum_Type::D_Pair) {
            const auto pair = std::static_pointer_cast<PairDatum>(cursor.base);
            items.push_back(pair->value.first);
            cursor = pair->value.second;
        }
        if (cursor.getType() != Datum_Type::D_NIL) {
            throw Incorrect_Form("Expected a proper list");
        }
        return items;
    }

    ASTNode analyze_expression(const Datum& datum, Frame::CompileEnv& env, bool top_level = false);

    std::vector<ASTNode> analyze_sequence(std::span<const Datum> expressions,
                                          Frame::CompileEnv& env, bool top_level = false)
    {
        std::vector<ASTNode> result;
        result.reserve(expressions.size());
        for (const auto& expression : expressions) {
            result.push_back(analyze_expression(expression, env, top_level));
        }
        return result;
    }

    ASTNode analyze_lambda(Datum formals, std::span<const Datum> body, Frame::CompileEnv& env)
    {
        if (body.empty()) {
            throw Incorrect_Form("lambda expects at least one body expression");
        }

        std::vector<std::string> parameters;
        std::optional<std::string> rest_parameter;
        std::unordered_set<std::string> parameter_names;
        const auto add_parameter = [&parameter_names](const Datum& parameter) {
            const auto symbol = std::dynamic_pointer_cast<SymbolDatum>(parameter.base);
            if (!symbol) {
                throw Incorrect_Form("lambda parameters must be symbols");
            }
            if (!parameter_names.insert(symbol->value).second) {
                throw Incorrect_Form("Duplicate lambda parameter: " + symbol->value);
            }
            return symbol->value;
        };

        while (formals.getType() == Datum_Type::D_Pair) {
            const auto pair = std::static_pointer_cast<PairDatum>(formals.base);
            parameters.push_back(add_parameter(pair->value.first));
            formals = pair->value.second;
        }
        Frame::CompileEnv local_env(&env, parameters);
        if (formals.getType() != Datum_Type::D_NIL) {
            rest_parameter = add_parameter(formals);
            local_env.add(*rest_parameter);
        }

        auto analyzed_body = analyze_sequence(body, local_env);
        return ASTNode(std::make_shared<LambdaNode>(
            std::move(parameters), std::move(rest_parameter), std::move(analyzed_body)));
    }

    ASTNode analyze_definition(std::span<const Datum> operands, Frame::CompileEnv& env)
    {
        if (operands.size() < 2) {
            throw Incorrect_Form("define expects a name and an initializer or procedure body");
        }
        const auto signature = std::dynamic_pointer_cast<PairDatum>(operands.front().base);
        const Datum& target = signature ? signature->value.first : operands.front();
        const auto name = std::dynamic_pointer_cast<SymbolDatum>(target.base);
        if (!name || (!signature && operands.size() != 2)) {
            throw Incorrect_Form("Invalid define target or initializer");
        }
        if (std::find(env.local_vars.begin(), env.local_vars.end(), name->value) != env.local_vars.end()) {
            throw SchemeException::Double_Definition("Already defined: " + name->value);
        }

        env.add(name->value);
        auto initializer = signature
            ? analyze_lambda(signature->value.second, operands.subspan(1), env)
            : analyze_expression(operands[1], env);
        return ASTNode(std::make_shared<DefineNode>(std::move(initializer)));
    }

    ASTNode analyze_expression(const Datum& datum, Frame::CompileEnv& env, bool top_level)
    {
        switch (datum.getType()) {
            case Datum_Type::D_Boolean:
            case Datum_Type::D_Integer:
            case Datum_Type::D_Rational:
            case Datum_Type::D_Character:
            case Datum_Type::D_String:
                return ASTNode(std::make_shared<LiteralNode>(datum));
            case Datum_Type::D_Symbol: {
                const auto symbol = std::static_pointer_cast<SymbolDatum>(datum.base);
                return ASTNode(std::make_shared<VariableNode>(resolve_variable(*symbol, env)));
            }
            case Datum_Type::D_Pair: {
                const auto items = unpack_list(datum);
                const auto keyword = std::dynamic_pointer_cast<SymbolDatum>(items.front().base);
                const auto operands = std::span<const Datum>(items).subspan(1);
                if (keyword && keyword->value == "quote") {
                    if (operands.size() != 1) {
                        throw Incorrect_Form("quote expects exactly one datum");
                    }
                    return ASTNode(std::make_shared<LiteralNode>(operands.front()));
                }
                if (keyword && keyword->value == "if") {
                    if (operands.size() != 2 && operands.size() != 3) {
                        throw Incorrect_Form("if expects two or three expressions");
                    }
                    auto test = analyze_expression(operands[0], env);
                    auto yes = analyze_expression(operands[1], env);
                    std::optional<ASTNode> no;
                    if (operands.size() == 3) {
                        no = analyze_expression(operands[2], env);
                    }
                    return ASTNode(std::make_shared<IfNode>(
                        std::move(test), std::move(yes), std::move(no)));
                }
                if (keyword && keyword->value == "set!") {
                    if (operands.size() != 2) {
                        throw Incorrect_Form("set! expects a variable and an expression");
                    }
                    const auto target = std::dynamic_pointer_cast<SymbolDatum>(operands[0].base);
                    if (!target) {
                        throw Incorrect_Form("set! target must be a symbol");
                    }
                    const auto address = resolve_variable(*target, env);
                    auto expression = analyze_expression(operands[1], env);
                    return ASTNode(std::make_shared<SetNode>(address, std::move(expression)));
                }
                if (keyword && keyword->value == "begin") {
                    if (operands.empty()) {
                        throw Incorrect_Form("begin expects at least one expression");
                    }
                    auto expressions = analyze_sequence(operands, env, top_level);
                    return ASTNode(std::make_shared<BeginNode>(std::move(expressions)));
                }
                if (keyword && keyword->value == "define") {
                    if (!top_level) {
                        throw Incorrect_Form("define is only allowed at the top level");
                    }
                    return analyze_definition(operands, env);
                }
                if (keyword && keyword->value == "lambda") {
                    if (operands.empty()) {
                        throw Incorrect_Form("lambda expects a parameter list and a body");
                    }
                    return analyze_lambda(operands.front(), operands.subspan(1), env);
                }
                auto procedure = analyze_expression(items.front(), env);
                auto arguments = analyze_sequence(operands, env);
                return ASTNode(std::make_shared<CallNode>(std::move(procedure), std::move(arguments)));
            }
            default:
                throw Incorrect_Form("Datum is not a valid expression");
        }
    }
}

namespace Analyzer {
    AST::ASTNode analyze(const Datum_Utility::Datum& datum, Frame::CompileEnv& env)
    {
        const auto original_size = env.local_vars.size();
        try {
            return analyze_expression(datum, env, env.is_global());
        } catch (...) {
            while (env.local_vars.size() > original_size) {
                env.remove_last();
            }
            throw;
        }
    }
}
