#include "ir_ast_lowerer.hpp"

#include <stdexcept>

namespace citu
{
namespace ir
{
namespace
{

std::unique_ptr<Expression> makeVariable(const std::string& name)
{
    auto expression = std::make_unique<VariableExpression>();
    expression->name = name;
    return expression;
}

std::unique_ptr<Expression> makeInteger(const std::string& value)
{
    auto expression = std::make_unique<IntegerLiteralExpression>();
    expression->value = value;
    return expression;
}

std::unique_ptr<Expression> makeCharacter(const std::string& value)
{
    auto expression = std::make_unique<CharacterLiteralExpression>();
    expression->value = value;
    return expression;
}

std::unique_ptr<Statement> makeAssignment(
    const std::string& destination,
    std::unique_ptr<Expression> expression)
{
    auto assignment = std::make_unique<AssignmentStatement>();
    assignment->name = destination;
    assignment->expression = std::move(expression);
    return assignment;
}

std::unique_ptr<Statement> makeDeclaration(const std::string& name,
                                           DataType type)
{
    auto declaration = std::make_unique<DeclarationStatement>();
    declaration->name = name;
    declaration->declaredType = type;
    return declaration;
}

BinaryOperator binaryOperator(Op op)
{
    switch (op)
    {
        case Op::Add: return BinaryOperator::Add;
        case Op::Subtract: return BinaryOperator::Subtract;
        case Op::Multiply: return BinaryOperator::Multiply;
        case Op::Divide: return BinaryOperator::Divide;
        default:
            throw std::runtime_error(
                "IR lowering error: instruction is not arithmetic.");
    }
}

}

std::unique_ptr<Expression> AstLowerer::makeOperandExpression(
    const Operand& operand,
    bool preserveType,
    std::vector<std::unique_ptr<Statement>>& prelude)
{
    if (operand.kind == OperandKind::Variable)
    {
        auto symbol = input->symbols.find(operand.value);
        if (symbol == input->symbols.end())
        {
            throw std::runtime_error(
                "IR lowering error: unknown variable '" + operand.value + "'.");
        }

        if (preserveType && symbol->second.type != operand.type)
        {
            const std::string typedName =
                "__typed" + std::to_string(nextTypedConstant++);
            declarations.push_back(makeDeclaration(typedName, operand.type));
            prelude.push_back(
                makeAssignment(typedName, makeVariable(operand.value)));
            return makeVariable(typedName);
        }

        return makeVariable(operand.value);
    }

    if (operand.kind == OperandKind::IntegerLiteral)
    {
        if (!preserveType || operand.type == DataType::Int32)
        {
            return makeInteger(operand.value);
        }

        const std::string typedName =
            "__typed" + std::to_string(nextTypedConstant++);
        declarations.push_back(makeDeclaration(typedName, operand.type));
        prelude.push_back(makeAssignment(typedName, makeInteger(operand.value)));
        return makeVariable(typedName);
    }

    if (operand.kind == OperandKind::CharacterLiteral)
    {
        return makeCharacter(operand.value);
    }

    throw std::runtime_error("IR lowering error: unknown operand kind.");
}

std::unique_ptr<Statement> AstLowerer::lowerInstruction(
    const Instruction& instruction)
{
    std::vector<std::unique_ptr<Statement>> prelude;
    std::unique_ptr<Expression> expression;

    if (instruction.op == Op::Copy)
    {
        expression = makeOperandExpression(instruction.left, false, prelude);
    }
    else if (instruction.op == Op::Add || instruction.op == Op::Subtract ||
             instruction.op == Op::Multiply || instruction.op == Op::Divide)
    {
        auto binary = std::make_unique<BinaryExpression>();
        binary->op = binaryOperator(instruction.op);
        binary->left = makeOperandExpression(instruction.left, true, prelude);
        binary->right = makeOperandExpression(instruction.right, true, prelude);
        expression = std::move(binary);
    }
    else
    {
        throw std::runtime_error(
            "IR lowering error: control-flow instruction needs a block.");
    }

    auto assignment = makeAssignment(instruction.destination,
                                     std::move(expression));
    if (prelude.empty())
    {
        return assignment;
    }

    auto block = std::make_unique<BlockStatement>();
    for (auto& statement : prelude)
    {
        block->statements.push_back(std::move(statement));
    }
    block->statements.push_back(std::move(assignment));
    return block;
}

void AstLowerer::lowerSimpleRange(
    std::size_t begin,
    std::size_t end,
    std::vector<std::unique_ptr<Statement>>& output)
{
    for (std::size_t index = begin; index < end; ++index)
    {
        const Instruction& instruction = input->instructions[index];
        if (instruction.op == Op::Label)
        {
            continue;
        }
        if (instruction.op == Op::Copy || instruction.op == Op::Add ||
            instruction.op == Op::Subtract || instruction.op == Op::Multiply ||
            instruction.op == Op::Divide)
        {
            output.push_back(lowerInstruction(instruction));
            continue;
        }

        throw std::runtime_error(
            "IR lowering error: unexpected jump in a straight-line block.");
    }
}

std::vector<std::unique_ptr<Statement>> AstLowerer::lowerRange(
    std::size_t begin,
    std::size_t end)
{
    std::vector<std::unique_ptr<Statement>> statements;
    std::size_t index = begin;

    while (index < end)
    {
        const Instruction& instruction = input->instructions[index];
        if (instruction.op != Op::Label)
        {
            statements.push_back(lowerInstruction(instruction));
            ++index;
            continue;
        }

        const std::string loopHead = instruction.target;
        std::size_t branchIndex = index + 1;
        while (branchIndex < end &&
               input->instructions[branchIndex].op != Op::JumpIfZero)
        {
            if (input->instructions[branchIndex].op == Op::Label)
            {
                break;
            }
            ++branchIndex;
        }

        if (branchIndex >= end ||
            input->instructions[branchIndex].op != Op::JumpIfZero)
        {
            ++index;
            continue;
        }

        const std::string loopEnd =
            input->instructions[branchIndex].target;
        std::size_t backJump = branchIndex + 1;
        while (backJump < end &&
               !(input->instructions[backJump].op == Op::Jump &&
                 input->instructions[backJump].target == loopHead))
        {
            ++backJump;
        }

        if (backJump >= end || backJump + 1 >= end ||
            input->instructions[backJump + 1].op != Op::Label ||
            input->instructions[backJump + 1].target != loopEnd)
        {
            throw std::runtime_error(
                "IR lowering error: malformed loop control-flow region.");
        }

        std::vector<std::unique_ptr<Statement>> conditionSetup;
        lowerSimpleRange(index + 1, branchIndex, conditionSetup);
        for (auto& setup : conditionSetup)
        {
            statements.push_back(std::move(setup));
        }

        auto loop = std::make_unique<WhileStatement>();
        std::vector<std::unique_ptr<Statement>> unusedPrelude;
        loop->condition = makeOperandExpression(
            input->instructions[branchIndex].left, false, unusedPrelude);

        auto body = std::make_unique<BlockStatement>();
        std::vector<std::unique_ptr<Statement>> bodyStatements =
            lowerRange(branchIndex + 1, backJump);
        for (auto& bodyStatement : bodyStatements)
        {
            body->statements.push_back(std::move(bodyStatement));
        }

        std::vector<std::unique_ptr<Statement>> nextConditionSetup;
        lowerSimpleRange(index + 1, branchIndex, nextConditionSetup);
        for (auto& setup : nextConditionSetup)
        {
            body->statements.push_back(std::move(setup));
        }

        loop->body = std::move(body);
        statements.push_back(std::move(loop));
        index = backJump + 2;
    }

    return statements;
}

std::unique_ptr<citu::Program> AstLowerer::lower(const Program& source)
{
    input = &source;
    declarations.clear();
    nextTypedConstant = 0;

    for (const auto& entry : source.symbols)
    {
        declarations.push_back(makeDeclaration(entry.first, entry.second.type));
    }

    std::vector<std::unique_ptr<Statement>> statements =
        lowerRange(0, source.instructions.size());

    auto program = std::make_unique<citu::Program>();
    for (auto& declaration : declarations)
    {
        program->statements.push_back(std::move(declaration));
    }
    for (auto& statement : statements)
    {
        program->statements.push_back(std::move(statement));
    }

    input = nullptr;
    return program;
}

}
}
