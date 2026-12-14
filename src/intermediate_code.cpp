#include "intermediate_code.hpp"

#include <sstream>
#include <stdexcept>

namespace citu
{
namespace ir
{
namespace
{

bool isIntegerType(DataType type)
{
    return type == DataType::Int16 || type == DataType::Int32 ||
           type == DataType::UInt16 || type == DataType::UInt32;
}

Op operationFor(BinaryOperator op)
{
    switch (op)
    {
        case BinaryOperator::Add: return Op::Add;
        case BinaryOperator::Subtract: return Op::Subtract;
        case BinaryOperator::Multiply: return Op::Multiply;
        case BinaryOperator::Divide: return Op::Divide;
    }

    throw std::runtime_error("IR generation error: unsupported operator.");
}

}

std::string dataTypeName(DataType type)
{
    switch (type)
    {
        case DataType::Int16: return "int16";
        case DataType::Int32: return "int32";
        case DataType::UInt16: return "uint16";
        case DataType::UInt32: return "uint32";
        case DataType::Char: return "char";
    }

    throw std::runtime_error("IR formatting error: invalid data type.");
}

void Generator::enterScope()
{
    scopes.emplace_back();
}

void Generator::exitScope()
{
    if (scopes.empty())
    {
        throw std::runtime_error("IR generation error: scope stack is empty.");
    }

    scopes.pop_back();
}

std::string Generator::declareVariable(
    const DeclarationStatement& declaration)
{
    if (scopes.empty())
    {
        throw std::runtime_error("IR generation error: no active scope.");
    }

    std::string identifier = "v" + std::to_string(nextVariable++);
    scopes.back().emplace(declaration.name, identifier);
    program.symbols.emplace(
        identifier, Symbol{declaration.name, declaration.declaredType, false});
    return identifier;
}

std::string Generator::resolveVariable(const std::string& name) const
{
    for (auto scope = scopes.rbegin(); scope != scopes.rend(); ++scope)
    {
        auto found = scope->find(name);
        if (found != scope->end())
        {
            return found->second;
        }
    }

    throw std::runtime_error("IR generation error: undeclared variable '" +
                             name + "'.");
}

std::string Generator::newTemporary(DataType type)
{
    std::string identifier = "t" + std::to_string(nextTemporary++);
    program.symbols.emplace(identifier, Symbol{"", type, true});
    return identifier;
}

std::string Generator::newLabel()
{
    return "L" + std::to_string(nextLabel++);
}

DataType Generator::expressionType(const Expression& expression) const
{
    if (auto variable = dynamic_cast<const VariableExpression*>(&expression))
    {
        const std::string identifier = resolveVariable(variable->name);
        return program.symbols.at(identifier).type;
    }

    if (dynamic_cast<const IntegerLiteralExpression*>(&expression) != nullptr)
    {
        return DataType::Int32;
    }

    if (dynamic_cast<const CharacterLiteralExpression*>(&expression) != nullptr)
    {
        return DataType::Char;
    }

    if (auto binary = dynamic_cast<const BinaryExpression*>(&expression))
    {
        const DataType left = expressionType(*binary->left);
        const DataType right = expressionType(*binary->right);
        if (!isIntegerType(left) || !isIntegerType(right))
        {
            throw std::runtime_error(
                "IR generation error: arithmetic operands must be integers.");
        }

        if (left == right)
        {
            return left;
        }
        if (left == DataType::Int32 || right == DataType::Int32)
        {
            return DataType::Int32;
        }
        if (left == DataType::UInt32 || right == DataType::UInt32)
        {
            return DataType::UInt32;
        }
        if (left == DataType::UInt16 || right == DataType::UInt16)
        {
            return DataType::UInt16;
        }
        return DataType::Int16;
    }

    throw std::runtime_error("IR generation error: unsupported expression.");
}

Operand Generator::lowerExpression(const Expression& expression)
{
    if (auto variable = dynamic_cast<const VariableExpression*>(&expression))
    {
        const std::string identifier = resolveVariable(variable->name);
        return {OperandKind::Variable, identifier,
                program.symbols.at(identifier).type};
    }

    if (auto integer =
            dynamic_cast<const IntegerLiteralExpression*>(&expression))
    {
        return {OperandKind::IntegerLiteral, integer->value, DataType::Int32};
    }

    if (auto character =
            dynamic_cast<const CharacterLiteralExpression*>(&expression))
    {
        return {OperandKind::CharacterLiteral, character->value, DataType::Char};
    }

    auto binary = dynamic_cast<const BinaryExpression*>(&expression);
    if (binary == nullptr)
    {
        throw std::runtime_error("IR generation error: unsupported expression.");
    }

    Operand left = lowerExpression(*binary->left);
    Operand right = lowerExpression(*binary->right);
    const DataType resultType = expressionType(expression);
    const std::string destination = newTemporary(resultType);
    program.instructions.push_back(
        {operationFor(binary->op), destination, left, right, "", resultType});
    return {OperandKind::Variable, destination, resultType};
}

void Generator::lowerBlock(const BlockStatement& block)
{
    enterScope();
    for (const auto& statement : block.statements)
    {
        lowerStatement(*statement);
    }
    exitScope();
}

void Generator::lowerStatement(const Statement& statement)
{
    if (auto declaration =
            dynamic_cast<const DeclarationStatement*>(&statement))
    {
        declareVariable(*declaration);
        return;
    }

    if (auto assignment =
            dynamic_cast<const AssignmentStatement*>(&statement))
    {
        const std::string destination = resolveVariable(assignment->name);
        Operand value = lowerExpression(*assignment->expression);
        program.instructions.push_back(
            {Op::Copy, destination, value, {}, "",
             program.symbols.at(destination).type});
        return;
    }

    if (auto loop = dynamic_cast<const WhileStatement*>(&statement))
    {
        const std::string begin = newLabel();
        const std::string end = newLabel();
        program.instructions.push_back(
            {Op::Label, "", {}, {}, begin, DataType::Int32});
        Operand condition = lowerExpression(*loop->condition);
        program.instructions.push_back(
            {Op::JumpIfZero, "", condition, {}, end, DataType::Int32});
        lowerBlock(*loop->body);
        program.instructions.push_back(
            {Op::Jump, "", {}, {}, begin, DataType::Int32});
        program.instructions.push_back(
            {Op::Label, "", {}, {}, end, DataType::Int32});
        return;
    }

    if (auto block = dynamic_cast<const BlockStatement*>(&statement))
    {
        lowerBlock(*block);
        return;
    }

    throw std::runtime_error("IR generation error: unsupported statement.");
}

Program Generator::generate(const citu::Program& source)
{
    program = Program{};
    scopes.clear();
    nextVariable = 0;
    nextTemporary = 0;
    nextLabel = 0;

    enterScope();
    for (const auto& statement : source.statements)
    {
        lowerStatement(*statement);
    }
    exitScope();

    return program;
}

std::string formatOperand(const Operand& operand)
{
    return operand.value;
}

std::string format(const Program& program)
{
    std::ostringstream output;
    output << "# Citu TAC v1\n";

    for (const auto& entry : program.symbols)
    {
        output << "var " << entry.first << " : "
               << dataTypeName(entry.second.type);
        if (!entry.second.sourceName.empty())
        {
            output << " # " << entry.second.sourceName;
        }
        output << '\n';
    }

    for (const Instruction& instruction : program.instructions)
    {
        switch (instruction.op)
        {
            case Op::Copy:
                output << instruction.destination << " = "
                       << formatOperand(instruction.left) << '\n';
                break;
            case Op::Add:
            case Op::Subtract:
            case Op::Multiply:
            case Op::Divide:
            {
                const char* symbol = instruction.op == Op::Add ? "+" :
                    instruction.op == Op::Subtract ? "-" :
                    instruction.op == Op::Multiply ? "*" : "/";
                output << instruction.destination << " = "
                       << formatOperand(instruction.left) << ' ' << symbol
                       << ' ' << formatOperand(instruction.right) << '\n';
                break;
            }
            case Op::Label:
                output << instruction.target << ":\n";
                break;
            case Op::Jump:
                output << "goto " << instruction.target << '\n';
                break;
            case Op::JumpIfZero:
                output << "ifz " << formatOperand(instruction.left)
                       << " goto " << instruction.target << '\n';
                break;
        }
    }

    return output.str();
}

}
}
