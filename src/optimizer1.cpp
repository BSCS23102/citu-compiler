#include "optimizer1.hpp"

#include <cstdint>
#include <limits>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

namespace citu
{
namespace ir
{
namespace
{

bool isSignedType(DataType type)
{
    return type == DataType::Int16 || type == DataType::Int32;
}

bool parseInteger(const Operand& operand, std::uint32_t& result)
{
    if (operand.kind != OperandKind::IntegerLiteral)
    {
        return false;
    }

    try
    {
        std::size_t parsed = 0;
        const unsigned long long value = std::stoull(operand.value, &parsed, 10);
        if (parsed != operand.value.size() ||
            value > std::numeric_limits<std::uint32_t>::max())
        {
            return false;
        }

        result = static_cast<std::uint32_t>(value);
        return true;
    }
    catch (const std::invalid_argument&)
    {
        return false;
    }
    catch (const std::out_of_range&)
    {
        return false;
    }
}

Operand integerOperand(std::uint32_t value, DataType type)
{
    return {OperandKind::IntegerLiteral, std::to_string(value), type};
}

void invalidate(std::unordered_map<std::string, Operand>& values,
                const std::string& destination)
{
    values.erase(destination);
    for (auto entry = values.begin(); entry != values.end();)
    {
        if (entry->second.kind == OperandKind::Variable &&
            entry->second.value == destination)
        {
            entry = values.erase(entry);
        }
        else
        {
            ++entry;
        }
    }
}

Operand substitute(const Operand& operand,
                   const std::unordered_map<std::string, Operand>& values)
{
    Operand result = operand;
    std::unordered_set<std::string> visited;

    while (result.kind == OperandKind::Variable)
    {
        auto found = values.find(result.value);
        if (found == values.end() || !visited.insert(result.value).second)
        {
            break;
        }
        result = found->second;
    }

    return result;
}

bool fold(const Instruction& instruction,
          std::uint32_t left,
          std::uint32_t right,
          std::uint32_t& result)
{
    switch (instruction.op)
    {
        case Op::Add:
            result = left + right;
            return true;
        case Op::Subtract:
            result = left - right;
            return true;
        case Op::Multiply:
            result = left * right;
            return true;
        case Op::Divide:
            if (right == 0)
            {
                return false;
            }

            if (isSignedType(instruction.resultType))
            {
                const std::int64_t signedLeft =
                    left <= static_cast<std::uint32_t>(
                                std::numeric_limits<std::int32_t>::max())
                        ? static_cast<std::int64_t>(left)
                        : static_cast<std::int64_t>(left) -
                              (static_cast<std::int64_t>(1) << 32);
                const std::int64_t signedRight =
                    right <= static_cast<std::uint32_t>(
                                 std::numeric_limits<std::int32_t>::max())
                        ? static_cast<std::int64_t>(right)
                        : static_cast<std::int64_t>(right) -
                              (static_cast<std::int64_t>(1) << 32);

                if (signedLeft == std::numeric_limits<std::int32_t>::min() &&
                    signedRight == -1)
                {
                    return false;
                }

                result = static_cast<std::uint32_t>(signedLeft / signedRight);
            }
            else
            {
                result = left / right;
            }
            return true;
        default:
            return false;
    }
}

void updateValueTable(const Instruction& instruction,
                      const Program& program,
                      std::unordered_map<std::string, Operand>& values)
{
    if (instruction.op != Op::Copy)
    {
        return;
    }

    Operand value = instruction.left;
    const DataType destinationType =
        program.symbols.at(instruction.destination).type;
    if (value.kind == OperandKind::IntegerLiteral ||
        value.kind == OperandKind::CharacterLiteral)
    {
        value.type = destinationType;
        values[instruction.destination] = value;
    }
    else if (value.kind == OperandKind::Variable &&
             value.type == destinationType)
    {
        values[instruction.destination] = value;
    }
}

void optimizeBlock(const Program& program,
                   const std::vector<Instruction>& instructions,
                   std::size_t begin,
                   std::size_t end,
                   std::vector<Instruction>& optimized,
                   std::unordered_map<std::string, Operand>& values)
{
    for (std::size_t index = begin; index < end; ++index)
    {
        Instruction instruction = instructions[index];

        if (instruction.op == Op::Label)
        {
            values.clear();
            optimized.push_back(instruction);
            continue;
        }

        if (instruction.op == Op::Copy)
        {
            instruction.left = substitute(instruction.left, values);
            invalidate(values, instruction.destination);
            updateValueTable(instruction, program, values);
            optimized.push_back(instruction);
            continue;
        }

        if (instruction.op == Op::JumpIfZero)
        {
            instruction.left = substitute(instruction.left, values);
            optimized.push_back(instruction);
            values.clear();
            continue;
        }

        if (instruction.op == Op::Jump)
        {
            optimized.push_back(instruction);
            values.clear();
            continue;
        }

        instruction.left = substitute(instruction.left, values);
        instruction.right = substitute(instruction.right, values);
        invalidate(values, instruction.destination);

        std::uint32_t left = 0;
        std::uint32_t right = 0;
        std::uint32_t folded = 0;
        if (parseInteger(instruction.left, left) &&
            parseInteger(instruction.right, right) &&
            fold(instruction, left, right, folded))
        {
            instruction.op = Op::Copy;
            instruction.left = integerOperand(folded, instruction.resultType);
            instruction.right = {};
            updateValueTable(instruction, program, values);
            optimized.push_back(instruction);
            continue;
        }

        bool simplified = false;
        if (instruction.op == Op::Add)
        {
            if (parseInteger(instruction.right, right) && right == 0)
            {
                instruction.op = Op::Copy;
                instruction.right = {};
                simplified = true;
            }
            else if (parseInteger(instruction.left, left) && left == 0)
            {
                instruction.op = Op::Copy;
                instruction.left = instruction.right;
                instruction.right = {};
                simplified = true;
            }
        }
        else if (instruction.op == Op::Subtract &&
                 parseInteger(instruction.right, right) && right == 0)
        {
            instruction.op = Op::Copy;
            instruction.right = {};
            simplified = true;
        }
        else if (instruction.op == Op::Multiply)
        {
            const bool leftConstant = parseInteger(instruction.left, left);
            const bool rightConstant = parseInteger(instruction.right, right);
            if ((leftConstant && left == 0) || (rightConstant && right == 0))
            {
                instruction.op = Op::Copy;
                instruction.left = integerOperand(0, instruction.resultType);
                instruction.right = {};
                simplified = true;
            }
            else if (leftConstant && left == 1)
            {
                instruction.op = Op::Copy;
                instruction.left = instruction.right;
                instruction.right = {};
                simplified = true;
            }
            else if (rightConstant && right == 1)
            {
                instruction.op = Op::Copy;
                instruction.right = {};
                simplified = true;
            }
            else if (leftConstant && left == 2)
            {
                const Operand value = instruction.right;
                instruction.op = Op::Add;
                instruction.left = value;
                instruction.right = value;
                instruction.right.type = instruction.resultType;
                simplified = true;
            }
            else if (rightConstant && right == 2)
            {
                instruction.op = Op::Add;
                instruction.right = instruction.left;
                instruction.right.type = instruction.resultType;
                simplified = true;
            }
        }
        else if (instruction.op == Op::Divide &&
                 parseInteger(instruction.right, right) && right == 1)
        {
            instruction.op = Op::Copy;
            instruction.right = {};
            simplified = true;
        }

        if (simplified)
        {
            updateValueTable(instruction, program, values);
        }
        optimized.push_back(instruction);
    }
}

}

Program Optimizer1::optimize(const Program& input) const
{
    Program output = input;
    output.instructions.clear();
    std::unordered_map<std::string, Operand> values;
    std::size_t begin = 0;
    while (begin < input.instructions.size())
    {
        if (input.instructions[begin].op == Op::Label)
        {
            values.clear();
            output.instructions.push_back(input.instructions[begin]);
            ++begin;
        }

        const std::size_t blockBegin = begin;
        std::size_t end = begin;
        while (end < input.instructions.size() &&
               input.instructions[end].op != Op::Label)
        {
            const Op op = input.instructions[end].op;
            ++end;
            if (op == Op::Jump || op == Op::JumpIfZero)
            {
                break;
            }
        }

        optimizeBlock(input, input.instructions, blockBegin, end,
                      output.instructions, values);
        begin = end;
        if (end > blockBegin &&
            (input.instructions[end - 1].op == Op::Jump ||
             input.instructions[end - 1].op == Op::JumpIfZero))
        {
            values.clear();
        }
    }

    return output;
}

}
}
