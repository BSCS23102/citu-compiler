#include "semantic_analyzer.hpp"

#include <cstdint>
#include <limits>
#include <sstream>

namespace citu
{

void SemanticAnalyzer::enterScope()
{
    scopes.emplace_back();
}

void SemanticAnalyzer::exitScope()
{
    if (!scopes.empty())
    {
        scopes.pop_back();
    }
}

bool SemanticAnalyzer::declare(const std::string& name, DataType type,
                               const SourceLocation& location)
{
    if (scopes.empty())
    {
        enterScope();
    }

    auto& currentScope = scopes.back();
    if (currentScope.find(name) != currentScope.end())
    {
        throwSemanticError(location,
                           "Duplicate declaration of variable '" + name + "'.");
    }

    currentScope.emplace(name, Symbol{type});
    return true;
}

const Symbol& SemanticAnalyzer::resolve(const std::string& name,
                                        const SourceLocation& location) const
{
    for (auto it = scopes.rbegin(); it != scopes.rend(); ++it)
    {
        auto found = it->find(name);
        if (found != it->end())
        {
            return found->second;
        }
    }

    throwSemanticError(location,
                       "Undeclared variable '" + name + "'.");
}

[[noreturn]] void SemanticAnalyzer::throwSemanticError(
    const SourceLocation& location,
    const std::string& message) const
{
    std::ostringstream error;
    error << "Semantic error at line " << location.line
          << ", column " << location.column << ": " << message;
    throw std::runtime_error(error.str());
}

bool SemanticAnalyzer::isIntegerType(DataType type)
{
    return type == DataType::Int16 || type == DataType::Int32 ||
           type == DataType::UInt16 || type == DataType::UInt32;
}

std::string SemanticAnalyzer::dataTypeName(DataType type)
{
    switch (type)
    {
        case DataType::Int16: return "int16";
        case DataType::Int32: return "int32";
        case DataType::UInt16: return "uint16";
        case DataType::UInt32: return "uint32";
        case DataType::Char: return "char";
    }
    return "unknown";
}

DataType SemanticAnalyzer::analyzeExpression(const Expression& expression)
{
    if (auto variable = dynamic_cast<const VariableExpression*>(&expression))
    {
        return resolve(variable->name, variable->location).type;
    }

    if (auto integer = dynamic_cast<const IntegerLiteralExpression*>(&expression))
    {
        return DataType::Int32;
    }

    if (auto character = dynamic_cast<const CharacterLiteralExpression*>(&expression))
    {
        return DataType::Char;
    }

    if (auto binary = dynamic_cast<const BinaryExpression*>(&expression))
    {
        DataType left = analyzeExpression(*binary->left);
        DataType right = analyzeExpression(*binary->right);

        if (left == DataType::Char || right == DataType::Char)
        {
            throwSemanticError(binary->location,
                               "Character values cannot be used in arithmetic expressions.");
        }

        if (!isIntegerType(left) || !isIntegerType(right))
        {
            throwSemanticError(binary->location,
                               "Arithmetic expressions require numeric operands.");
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

    throwSemanticError(expression.location,
                       "Unsupported expression type.");
}

void SemanticAnalyzer::analyzeBlock(const BlockStatement& block)
{
    enterScope();

    for (const auto& statement : block.statements)
    {
        analyzeStatement(*statement);
    }

    exitScope();
}

void SemanticAnalyzer::analyzeStatement(const Statement& statement)
{
    if (auto declaration = dynamic_cast<const DeclarationStatement*>(&statement))
    {
        declare(declaration->name, declaration->declaredType,
                declaration->location);
        return;
    }

    if (auto assignment = dynamic_cast<const AssignmentStatement*>(&statement))
    {
        const Symbol& target = resolve(assignment->name, assignment->location);
        DataType expressionType = analyzeExpression(*assignment->expression);

        bool integerLiteral = dynamic_cast<const IntegerLiteralExpression*>(
                                  assignment->expression.get()) != nullptr;
        bool characterLiteral = dynamic_cast<const CharacterLiteralExpression*>(
                                    assignment->expression.get()) != nullptr;

        if (integerLiteral && isIntegerType(target.type))
        {
            const auto& literal = static_cast<const IntegerLiteralExpression&>(
                *assignment->expression);

            try
            {
                unsigned long long value = std::stoull(literal.value);

                bool inRange = true;
                if (target.type == DataType::Int16)
                    inRange = value <= 32767ULL;
                else if (target.type == DataType::Int32)
                    inRange = value <= 2147483647ULL;
                else if (target.type == DataType::UInt16)
                    inRange = value <= 65535ULL;
                else if (target.type == DataType::UInt32)
                    inRange = value <= 4294967295ULL;

                if (!inRange)
                {
                    throwSemanticError(assignment->location,
                        "Integer literal is outside the range of '" +
                        dataTypeName(target.type) + "'.");
                }
            }
            catch (const std::invalid_argument&)
            {
                throwSemanticError(assignment->location,
                                   "Invalid integer literal.");
            }
            catch (const std::out_of_range&)
            {
                throwSemanticError(assignment->location,
                                   "Integer literal is out of range.");
            }

            return;
        }

        if (characterLiteral)
        {
            if (target.type != DataType::Char)
            {
                throwSemanticError(assignment->location,
                    "Cannot assign character literal to '" +
                    dataTypeName(target.type) + "'.");
            }
            return;
        }

        if (expressionType != target.type)
        {
            bool compatibleIntegers =
                isIntegerType(expressionType) && isIntegerType(target.type);

            if (!compatibleIntegers)
            {
                throwSemanticError(assignment->location,
                    "Type mismatch: cannot assign '" + dataTypeName(expressionType) +
                    "' to '" + dataTypeName(target.type) + "'.");
            }
        }
        return;
    }

    if (auto whileStatement = dynamic_cast<const WhileStatement*>(&statement))
    {
        DataType conditionType = analyzeExpression(*whileStatement->condition);
        if (!isIntegerType(conditionType))
        {
            throwSemanticError(whileStatement->location,
                               "Loop condition must have an integer type.");
        }
        analyzeBlock(*whileStatement->body);
        return;
    }

    if (auto block = dynamic_cast<const BlockStatement*>(&statement))
    {
        analyzeBlock(*block);
        return;
    }

    throwSemanticError(statement.location,
                       "Unsupported statement type.");
}

void SemanticAnalyzer::analyze(const Program& program)
{
    scopes.clear();
    enterScope();

    for (const auto& statement : program.statements)
    {
        analyzeStatement(*statement);
    }

    exitScope();
}

}

