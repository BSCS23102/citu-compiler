#include "code_generator.hpp"

#include <cstdint>
#include <limits>
#include <sstream>
#include <stdexcept>

namespace citu
{
namespace
{

unsigned int parseIntegerLiteral(const std::string& value)
{
    try
    {
        std::size_t parsed = 0;
        unsigned long long number = std::stoull(value, &parsed, 10);
        if (parsed != value.size() ||
            number > std::numeric_limits<std::uint32_t>::max())
        {
            throw std::runtime_error("Integer literal exceeds the 32-bit code-generation range.");
        }
        return static_cast<unsigned int>(number);
    }
    catch (const std::invalid_argument&)
    {
        throw std::runtime_error("Invalid integer literal in AST.");
    }
    catch (const std::out_of_range&)
    {
        throw std::runtime_error("Integer literal exceeds the 32-bit code-generation range.");
    }
}

unsigned int characterValue(const std::string& value)
{
    if (value.size() < 3 || value.front() != '\'' || value.back() != '\'')
    {
        throw std::runtime_error("Invalid character literal in AST.");
    }

    if (value[1] != '\\')
    {
        if (value.size() != 3)
            throw std::runtime_error("Invalid character literal in AST.");
        return static_cast<unsigned char>(value[1]);
    }

    if (value.size() != 4)
        throw std::runtime_error("Invalid escaped character literal in AST.");

    switch (value[2])
    {
        case 'n': return '\n';
        case 't': return '\t';
        case '\'': return '\'';
        case '\\': return '\\';
        default: throw std::runtime_error("Unsupported character escape in AST.");
    }
}

bool isSignedType(DataType type)
{
    return type == DataType::Int16 || type == DataType::Int32;
}

}

std::string CodeGenerator::newTemporary()
{
    std::string name = "__tmp" + std::to_string(nextTemporary++);
    dataLines.push_back(name + " dw 0, 0");
    return name;
}

std::string CodeGenerator::newLabel(const std::string& prefix)
{
    return "__" + prefix + std::to_string(nextLabel++);
}

void CodeGenerator::addCode(const std::string& line)
{
    codeLines.push_back(line);
}

void CodeGenerator::collectDeclaration(const Statement& statement)
{
    if (auto declaration = dynamic_cast<const DeclarationStatement*>(&statement))
    {
        std::string label = "__var" + std::to_string(nextVariable++);
        declarationLabels.emplace(declaration, label);
        dataLines.push_back(label + " dw 0, 0");
        return;
    }

    if (auto block = dynamic_cast<const BlockStatement*>(&statement))
    {
        collectDeclarations(block->statements);
        return;
    }

    if (auto loop = dynamic_cast<const WhileStatement*>(&statement))
    {
        collectDeclaration(*loop->body);
    }
}

void CodeGenerator::collectDeclarations(
    const std::vector<std::unique_ptr<Statement>>& statements)
{
    for (const auto& statement : statements)
    {
        collectDeclaration(*statement);
    }
}

const std::string& CodeGenerator::resolveVariable(const std::string& name) const
{
    for (auto scope = variableScopes.rbegin(); scope != variableScopes.rend(); ++scope)
    {
        auto found = scope->find(name);
        if (found != scope->end())
            return found->second;
    }

    throw std::runtime_error("Code generation error: undeclared variable '" + name + "'.");
}

DataType CodeGenerator::resolveType(const std::string& name) const
{
    for (auto scope = typeScopes.rbegin(); scope != typeScopes.rend(); ++scope)
    {
        auto found = scope->find(name);
        if (found != scope->end())
            return found->second;
    }

    throw std::runtime_error("Code generation error: undeclared variable '" + name + "'.");
}

DataType CodeGenerator::expressionType(const Expression& expression) const
{
    if (auto variable = dynamic_cast<const VariableExpression*>(&expression))
        return resolveType(variable->name);

    if (dynamic_cast<const IntegerLiteralExpression*>(&expression))
        return DataType::Int32;

    if (dynamic_cast<const CharacterLiteralExpression*>(&expression))
        return DataType::Char;

    if (auto binary = dynamic_cast<const BinaryExpression*>(&expression))
    {
        DataType left = expressionType(*binary->left);
        DataType right = expressionType(*binary->right);
        if (left == right)
            return left;
        if (left == DataType::Int32 || right == DataType::Int32)
            return DataType::Int32;
        if (left == DataType::UInt32 || right == DataType::UInt32)
            return DataType::UInt32;
        if (left == DataType::UInt16 || right == DataType::UInt16)
            return DataType::UInt16;
        return DataType::Int16;
    }

    throw std::runtime_error("Code generation error: unsupported expression node.");
}

bool CodeGenerator::tryFoldConstant(
    const Expression& expression, unsigned int& value) const
{
    if (auto integer = dynamic_cast<const IntegerLiteralExpression*>(&expression))
    {
        value = parseIntegerLiteral(integer->value);
        return true;
    }

    auto binary = dynamic_cast<const BinaryExpression*>(&expression);
    if (binary == nullptr)
        return false;

    unsigned int left = 0;
    unsigned int right = 0;
    if (!tryFoldConstant(*binary->left, left) ||
        !tryFoldConstant(*binary->right, right))
    {
        return false;
    }

    switch (binary->op)
    {
        case BinaryOperator::Add:
            value = left + right;
            return true;
        case BinaryOperator::Subtract:
            value = left - right;
            return true;
        case BinaryOperator::Multiply:
            value = left * right;
            return true;
        case BinaryOperator::Divide:
            if (right == 0)
                return false;
            if (expressionType(expression) == DataType::UInt32)
                value = left / right;
            else
            {
                std::int32_t signedLeft = static_cast<std::int32_t>(left);
                std::int32_t signedRight = static_cast<std::int32_t>(right);
                if (signedLeft == std::numeric_limits<std::int32_t>::min() &&
                    signedRight == -1)
                    return false;
                value = static_cast<unsigned int>(signedLeft / signedRight);
            }
            return true;
    }

    return false;
}

std::string CodeGenerator::emitExpression(const Expression& expression)
{
    std::string result = newTemporary();
    unsigned int foldedValue = 0;
    if (tryFoldConstant(expression, foldedValue))
    {
        addCode("    mov ax, " + std::to_string(foldedValue & 0xFFFFU));
        addCode("    mov " + result + ", ax");
        addCode("    mov ax, " + std::to_string(foldedValue >> 16));
        addCode("    mov " + result + "+2, ax");
        return result;
    }

    if (auto variable = dynamic_cast<const VariableExpression*>(&expression))
    {
        const std::string& source = resolveVariable(variable->name);
        DataType type = resolveType(variable->name);
        addCode("    mov ax, " + source);
        addCode("    mov " + result + ", ax");
        if (type == DataType::Int32 || type == DataType::UInt32)
            addCode("    mov ax, " + source + "+2");
        else if (isSignedType(type))
        {
            addCode("    cwd");
            addCode("    mov ax, dx");
        }
        else
        {
            addCode("    xor ax, ax");
        }
        addCode("    mov " + result + "+2, ax");
        return result;
    }

    if (auto integer = dynamic_cast<const IntegerLiteralExpression*>(&expression))
    {
        unsigned int number = parseIntegerLiteral(integer->value);
        addCode("    mov ax, " + std::to_string(number & 0xFFFFU));
        addCode("    mov " + result + ", ax");
        addCode("    mov ax, " + std::to_string(number >> 16));
        addCode("    mov " + result + "+2, ax");
        return result;
    }

    if (auto character = dynamic_cast<const CharacterLiteralExpression*>(&expression))
    {
        addCode("    mov ax, " + std::to_string(characterValue(character->value)));
        addCode("    mov " + result + ", ax");
        addCode("    mov word ptr " + result + "+2, 0");
        return result;
    }

    auto binary = dynamic_cast<const BinaryExpression*>(&expression);
    if (binary == nullptr)
        throw std::runtime_error("Code generation error: unsupported expression node.");

    std::string left = emitExpression(*binary->left);
    std::string right = emitExpression(*binary->right);

    switch (binary->op)
    {
        case BinaryOperator::Add:
        case BinaryOperator::Subtract:
            addCode("    mov ax, " + left);
            addCode(std::string("    ") +
                    (binary->op == BinaryOperator::Add ? "add" : "sub") +
                    " ax, " + right);
            addCode("    mov " + result + ", ax");
            addCode("    mov ax, " + left + "+2");
            addCode(std::string("    ") +
                    (binary->op == BinaryOperator::Add ? "adc" : "sbb") +
                    " ax, " + right + "+2");
            addCode("    mov " + result + "+2, ax");
            break;

        case BinaryOperator::Multiply:
            addCode("    mov ax, " + left);
            addCode("    mul word ptr " + right);
            addCode("    mov " + result + ", ax");
            addCode("    mov bp, dx");
            addCode("    mov ax, " + left);
            addCode("    mul word ptr " + right + "+2");
            addCode("    add bp, ax");
            addCode("    mov ax, " + left + "+2");
            addCode("    mul word ptr " + right);
            addCode("    add bp, ax");
            addCode("    mov " + result + "+2, bp");
            break;

        case BinaryOperator::Divide:
        {
            needsDivisionHelper = true;
            bool signedDivision = isSignedType(expressionType(expression));
            if (signedDivision)
                needsSignedDivisionHelper = true;
            addCode("    mov ax, " + left);
            addCode("    mov __div_qlo, ax");
            addCode("    mov ax, " + left + "+2");
            addCode("    mov __div_qhi, ax");
            addCode("    mov ax, " + right);
            addCode("    mov __div_dlo, ax");
            addCode("    mov ax, " + right + "+2");
            addCode("    mov __div_dhi, ax");
            addCode(std::string("    call ") +
                    (signedDivision ? "__sdiv32" : "__udiv32"));
            addCode("    mov ax, __div_qlo");
            addCode("    mov " + result + ", ax");
            addCode("    mov ax, __div_qhi");
            addCode("    mov " + result + "+2, ax");
            break;
        }
    }

    return result;
}

void CodeGenerator::emitBlock(const BlockStatement& block)
{
    emitStatements(block.statements, true);
}

void CodeGenerator::emitStatement(const Statement& statement)
{
    if (auto declaration = dynamic_cast<const DeclarationStatement*>(&statement))
    {
        auto label = declarationLabels.find(declaration);
        if (label == declarationLabels.end())
            throw std::runtime_error("Code generation error: missing declaration storage.");

        variableScopes.back()[declaration->name] = label->second;
        typeScopes.back()[declaration->name] = declaration->declaredType;
        return;
    }

    if (auto assignment = dynamic_cast<const AssignmentStatement*>(&statement))
    {
        const std::string& destination = resolveVariable(assignment->name);
        DataType targetType = resolveType(assignment->name);
        std::string value = emitExpression(*assignment->expression);
        addCode("    mov ax, " + value);
        addCode("    mov " + destination + ", ax");
        if (targetType == DataType::Int32 || targetType == DataType::UInt32)
        {
            addCode("    mov ax, " + value + "+2");
            addCode("    mov " + destination + "+2, ax");
        }
        return;
    }

    if (auto loop = dynamic_cast<const WhileStatement*>(&statement))
    {
        std::string begin = newLabel("while");
        std::string end = newLabel("wend");
        addCode(begin + ":");
        std::string condition = emitExpression(*loop->condition);
        addCode("    mov ax, " + condition);
        addCode("    or ax, " + condition + "+2");
        addCode("    jz " + end);
        emitBlock(*loop->body);
        addCode("    jmp " + begin);
        addCode(end + ":");
        return;
    }

    if (auto block = dynamic_cast<const BlockStatement*>(&statement))
    {
        emitBlock(*block);
        return;
    }

    throw std::runtime_error("Code generation error: unsupported statement node.");
}

void CodeGenerator::emitStatements(
    const std::vector<std::unique_ptr<Statement>>& statements,
    bool createScope)
{
    if (createScope)
    {
        variableScopes.emplace_back();
        typeScopes.emplace_back();
    }

    for (const auto& statement : statements)
        emitStatement(*statement);

    if (createScope)
    {
        variableScopes.pop_back();
        typeScopes.pop_back();
    }
}

void CodeGenerator::emitDivisionHelpers()
{
    dataLines.push_back("__div_qlo dw 0");
    dataLines.push_back("__div_qhi dw 0");
    dataLines.push_back("__div_dlo dw 0");
    dataLines.push_back("__div_dhi dw 0");
    dataLines.push_back("__div_rlo dw 0");
    dataLines.push_back("__div_rhi dw 0");
    if (needsSignedDivisionHelper)
        dataLines.push_back("__div_sign dw 0");

    if (needsSignedDivisionHelper)
    {
        addCode("__sdiv32:");
        addCode("    mov ax, __div_qhi");
        addCode("    xor ax, __div_dhi");
        addCode("    and ax, 8000h");
        addCode("    mov __div_sign, ax");
        addCode("    test word ptr __div_qhi, 8000h");
        std::string dividendPositive = newLabel("dividend_positive");
        addCode("    jz " + dividendPositive);
        addCode("    not word ptr __div_qlo");
        addCode("    not word ptr __div_qhi");
        addCode("    add word ptr __div_qlo, 1");
        addCode("    adc word ptr __div_qhi, 0");
        addCode(dividendPositive + ":");
        addCode("    test word ptr __div_dhi, 8000h");
        std::string divisorPositive = newLabel("divisor_positive");
        addCode("    jz " + divisorPositive);
        addCode("    not word ptr __div_dlo");
        addCode("    not word ptr __div_dhi");
        addCode("    add word ptr __div_dlo, 1");
        addCode("    adc word ptr __div_dhi, 0");
        addCode(divisorPositive + ":");
        addCode("    call __udiv32");
        addCode("    cmp word ptr __div_sign, 0");
        std::string quotientPositive = newLabel("quotient_positive");
        addCode("    jz " + quotientPositive);
        addCode("    not word ptr __div_qlo");
        addCode("    not word ptr __div_qhi");
        addCode("    add word ptr __div_qlo, 1");
        addCode("    adc word ptr __div_qhi, 0");
        addCode(quotientPositive + ":");
        addCode("    ret");
    }

    addCode("__udiv32:");
    addCode("    mov word ptr __div_rlo, 0");
    addCode("    mov word ptr __div_rhi, 0");
    addCode("    mov ax, __div_dlo");
    addCode("    or ax, __div_dhi");
    std::string divisorNonzero = newLabel("divisor_nonzero");
    addCode("    jnz " + divisorNonzero);
    addCode("    mov ax, 4c01h");
    addCode("    int 21h");
    addCode(divisorNonzero + ":");
    addCode("    mov cx, 32");
    std::string divisionLoop = newLabel("div_loop");
    std::string skipSubtract = newLabel("div_skip_sub");
    std::string subtract = newLabel("div_subtract");
    addCode(divisionLoop + ":");
    addCode("    shl word ptr __div_qlo, 1");
    addCode("    rcl word ptr __div_qhi, 1");
    addCode("    rcl word ptr __div_rlo, 1");
    addCode("    rcl word ptr __div_rhi, 1");
    addCode("    jc " + subtract);
    addCode("    mov ax, __div_rhi");
    addCode("    cmp ax, __div_dhi");
    addCode("    ja " + subtract);
    addCode("    jb " + skipSubtract);
    addCode("    mov ax, __div_rlo");
    addCode("    cmp ax, __div_dlo");
    addCode("    jb " + skipSubtract);
    addCode(subtract + ":");
    addCode("    mov ax, __div_rlo");
    addCode("    sub ax, __div_dlo");
    addCode("    mov __div_rlo, ax");
    addCode("    mov ax, __div_rhi");
    addCode("    sbb ax, __div_dhi");
    addCode("    mov __div_rhi, ax");
    addCode("    or word ptr __div_qlo, 1");
    addCode(skipSubtract + ":");
    addCode("    loop " + divisionLoop);
    addCode("    ret");
}

std::string CodeGenerator::generate(const Program& program)
{
    dataLines.clear();
    codeLines.clear();
    declarationLabels.clear();
    variableScopes.clear();
    typeScopes.clear();
    nextVariable = 0;
    nextTemporary = 0;
    nextLabel = 0;
    needsDivisionHelper = false;
    needsSignedDivisionHelper = false;

    collectDeclarations(program.statements);
    emitStatements(program.statements, true);

    if (needsDivisionHelper)
    {
        addCode("    jmp __program_exit");
        emitDivisionHelpers();
    }

    std::ostringstream assembly;
    assembly << ".MODEL SMALL\n";
    assembly << ".STACK 100h\n";
    assembly << ".DATA\n";
    for (const std::string& line : dataLines)
        assembly << line << '\n';
    assembly << ".CODE\n";
    assembly << "start:\n";
    assembly << "    mov ax, @data\n";
    assembly << "    mov ds, ax\n";
    for (const std::string& line : codeLines)
        assembly << line << '\n';
    if (needsDivisionHelper)
        assembly << "__program_exit:\n";
    assembly << "    mov ax, 4c00h\n";
    assembly << "    int 21h\n";
    assembly << "END start\n";
    return assembly.str();
}

}
