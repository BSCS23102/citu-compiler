#include "optimizer2.hpp"

#include <algorithm>
#include <deque>
#include <set>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

namespace citu
{
namespace ir
{
namespace
{

struct BasicBlock
{
    std::size_t begin;
    std::size_t end;
    std::vector<std::size_t> predecessors;
    std::vector<std::size_t> successors;
};

bool isArithmetic(Op op)
{
    return op == Op::Add || op == Op::Subtract ||
           op == Op::Multiply || op == Op::Divide;
}

bool writesDestination(const Instruction& instruction)
{
    return instruction.op == Op::Copy || isArithmetic(instruction.op);
}

void addEdge(std::vector<std::size_t>& edges, std::size_t target)
{
    if (std::find(edges.begin(), edges.end(), target) == edges.end())
    {
        edges.push_back(target);
    }
}

std::vector<BasicBlock> buildControlFlowGraph(const Program& program)
{
    const std::size_t count = program.instructions.size();
    if (count == 0)
    {
        return {};
    }

    std::vector<bool> leaders(count, false);
    leaders[0] = true;
    for (std::size_t index = 0; index < count; ++index)
    {
        const Instruction& instruction = program.instructions[index];
        if (instruction.op == Op::Label)
        {
            leaders[index] = true;
        }
        if ((instruction.op == Op::Jump ||
             instruction.op == Op::JumpIfZero) &&
            index + 1 < count)
        {
            leaders[index + 1] = true;
        }
    }

    std::vector<BasicBlock> blocks;
    std::vector<std::size_t> blockForInstruction(count);
    for (std::size_t index = 0; index < count;)
    {
        const std::size_t begin = index;
        ++index;
        while (index < count && !leaders[index])
        {
            ++index;
        }

        const std::size_t blockIndex = blocks.size();
        blocks.push_back({begin, index, {}, {}});
        for (std::size_t instructionIndex = begin;
             instructionIndex < index; ++instructionIndex)
        {
            blockForInstruction[instructionIndex] = blockIndex;
        }
    }

    std::unordered_map<std::string, std::size_t> labelBlocks;
    for (std::size_t blockIndex = 0; blockIndex < blocks.size(); ++blockIndex)
    {
        const BasicBlock& block = blocks[blockIndex];
        for (std::size_t index = block.begin; index < block.end; ++index)
        {
            const Instruction& instruction = program.instructions[index];
            if (instruction.op == Op::Label)
            {
                if (!labelBlocks.emplace(instruction.target, blockIndex).second)
                {
                    throw std::runtime_error(
                        "Optimizer 2 error: duplicate label '" +
                        instruction.target + "'.");
                }
            }
        }
    }

    for (std::size_t blockIndex = 0; blockIndex < blocks.size(); ++blockIndex)
    {
        BasicBlock& block = blocks[blockIndex];
        const Instruction& last = program.instructions[block.end - 1];
        if (last.op == Op::Jump || last.op == Op::JumpIfZero)
        {
            auto target = labelBlocks.find(last.target);
            if (target == labelBlocks.end())
            {
                throw std::runtime_error(
                    "Optimizer 2 error: jump to undefined label '" +
                    last.target + "'.");
            }
            addEdge(block.successors, target->second);
        }

        if (last.op != Op::Jump && blockIndex + 1 < blocks.size())
        {
            addEdge(block.successors, blockIndex + 1);
        }

        for (std::size_t successor : block.successors)
        {
            addEdge(blocks[successor].predecessors, blockIndex);
        }
    }

    return blocks;
}

std::vector<bool> findReachable(const std::vector<BasicBlock>& blocks)
{
    std::vector<bool> reachable(blocks.size(), false);
    if (blocks.empty())
    {
        return reachable;
    }

    std::deque<std::size_t> pending;
    pending.push_back(0);
    reachable[0] = true;

    while (!pending.empty())
    {
        const std::size_t current = pending.front();
        pending.pop_front();
        for (std::size_t successor : blocks[current].successors)
        {
            if (!reachable[successor])
            {
                reachable[successor] = true;
                pending.push_back(successor);
            }
        }
    }

    return reachable;
}

void removeUnreachableBlocks(Program& program)
{
    const std::vector<BasicBlock> blocks = buildControlFlowGraph(program);
    const std::vector<bool> reachable = findReachable(blocks);
    std::vector<Instruction> instructions;

    for (std::size_t index = 0; index < blocks.size(); ++index)
    {
        if (reachable[index])
        {
            instructions.insert(
                instructions.end(),
                program.instructions.begin() +
                    static_cast<std::ptrdiff_t>(blocks[index].begin),
                program.instructions.begin() +
                    static_cast<std::ptrdiff_t>(blocks[index].end));
        }
    }

    program.instructions = std::move(instructions);
}

std::string operandKey(const Operand& operand)
{
    return std::to_string(static_cast<int>(operand.kind)) + ":" +
           std::to_string(static_cast<int>(operand.type)) + ":" +
           std::to_string(operand.value.size()) + ":" + operand.value;
}

std::string expressionKey(const Instruction& instruction)
{
    std::string left = operandKey(instruction.left);
    std::string right = operandKey(instruction.right);
    if ((instruction.op == Op::Add || instruction.op == Op::Multiply) &&
        right < left)
    {
        std::swap(left, right);
    }

    return std::to_string(static_cast<int>(instruction.op)) + ":" +
           std::to_string(static_cast<int>(instruction.resultType)) + ":" +
           left + ":" + right;
}

bool expressionUses(const Instruction& instruction,
                    const std::string& variable)
{
    return (instruction.left.kind == OperandKind::Variable &&
            instruction.left.value == variable) ||
           (instruction.right.kind == OperandKind::Variable &&
            instruction.right.value == variable);
}

using AvailableExpressions = std::unordered_map<std::string, std::string>;

void killExpressions(AvailableExpressions& available,
                     const std::string& destination,
                     const std::unordered_map<std::string, Instruction>&
                         expressions)
{
    for (auto entry = available.begin(); entry != available.end();)
    {
        auto expression = expressions.find(entry->first);
        const bool invalidOperand =
            expression != expressions.end() &&
            expressionUses(expression->second, destination);
        if (entry->second == destination || invalidOperand)
        {
            entry = available.erase(entry);
        }
        else
        {
            ++entry;
        }
    }
}

AvailableExpressions transferBlock(
    const Program& program,
    const BasicBlock& block,
    AvailableExpressions available,
    std::unordered_map<std::string, Instruction>& expressions)
{
    for (std::size_t index = block.begin; index < block.end; ++index)
    {
        const Instruction& instruction = program.instructions[index];
        if (writesDestination(instruction))
        {
            killExpressions(available, instruction.destination, expressions);
        }
        if (isArithmetic(instruction.op))
        {
            const std::string key = expressionKey(instruction);
            expressions.emplace(key, instruction);
            available[key] = instruction.destination;
        }
    }

    return available;
}

AvailableExpressions intersectPredecessors(
    const BasicBlock& block,
    const std::vector<AvailableExpressions>& outgoing)
{
    if (block.predecessors.empty())
    {
        return {};
    }

    AvailableExpressions result = outgoing[block.predecessors.front()];
    for (std::size_t index = 1; index < block.predecessors.size(); ++index)
    {
        const AvailableExpressions& predecessor =
            outgoing[block.predecessors[index]];
        for (auto entry = result.begin(); entry != result.end();)
        {
            auto found = predecessor.find(entry->first);
            if (found == predecessor.end() || found->second != entry->second)
            {
                entry = result.erase(entry);
            }
            else
            {
                ++entry;
            }
        }
    }

    return result;
}

void eliminateCommonSubexpressions(Program& program)
{
    std::vector<BasicBlock> blocks = buildControlFlowGraph(program);
    if (blocks.empty())
    {
        return;
    }

    const std::vector<bool> reachable = findReachable(blocks);
    std::unordered_map<std::string, Instruction> expressions;
    std::unordered_set<std::string> universe;
    for (const Instruction& instruction : program.instructions)
    {
        if (isArithmetic(instruction.op))
        {
            const std::string key = expressionKey(instruction);
            expressions.emplace(key, instruction);
            universe.insert(key);
        }
    }

    AvailableExpressions top;
    for (const std::string& expression : universe)
    {
        top.emplace(expression, "");
    }

    std::vector<AvailableExpressions> incoming(blocks.size(), top);
    std::vector<AvailableExpressions> outgoing(blocks.size(), top);
    incoming[0].clear();
    outgoing[0] = transferBlock(program, blocks[0], {}, expressions);

    bool changed = true;
    while (changed)
    {
        changed = false;
        for (std::size_t index = 0; index < blocks.size(); ++index)
        {
            if (!reachable[index])
            {
                continue;
            }

            AvailableExpressions nextIn;
            if (index != 0)
            {
                nextIn = intersectPredecessors(blocks[index], outgoing);
            }
            AvailableExpressions nextOut =
                transferBlock(program, blocks[index], nextIn, expressions);

            if (nextIn != incoming[index] || nextOut != outgoing[index])
            {
                incoming[index] = std::move(nextIn);
                outgoing[index] = std::move(nextOut);
                changed = true;
            }
        }
    }

    std::vector<Instruction> rewritten;
    rewritten.reserve(program.instructions.size());
    for (std::size_t blockIndex = 0; blockIndex < blocks.size(); ++blockIndex)
    {
        if (!reachable[blockIndex])
        {
            continue;
        }

        AvailableExpressions available = incoming[blockIndex];
        const BasicBlock& block = blocks[blockIndex];
        for (std::size_t index = block.begin; index < block.end; ++index)
        {
            Instruction instruction = program.instructions[index];
            if (writesDestination(instruction))
            {
                killExpressions(available, instruction.destination, expressions);
            }

            if (isArithmetic(instruction.op))
            {
                const std::string key = expressionKey(instruction);
                auto found = available.find(key);
                if (found != available.end() && !found->second.empty() &&
                    found->second != instruction.destination)
                {
                    auto symbol = program.symbols.find(found->second);
                    if (symbol == program.symbols.end())
                    {
                        throw std::runtime_error(
                            "Optimizer 2 error: CSE value has no symbol.");
                    }

                    instruction.op = Op::Copy;
                    instruction.left = {
                        OperandKind::Variable, found->second,
                        symbol->second.type};
                    instruction.right = {};
                }
                else
                {
                    available[key] = instruction.destination;
                }
            }

            rewritten.push_back(instruction);
        }
    }

    program.instructions = std::move(rewritten);
}

void addOperandUse(const Operand& operand, std::set<std::string>& values)
{
    if (operand.kind == OperandKind::Variable)
    {
        values.insert(operand.value);
    }
}

void instructionUseDef(const Instruction& instruction,
                       std::set<std::string>& uses,
                       std::set<std::string>& definitions)
{
    if (instruction.op == Op::Copy || isArithmetic(instruction.op))
    {
        if (instruction.op == Op::Copy)
        {
            addOperandUse(instruction.left, uses);
        }
        else
        {
            addOperandUse(instruction.left, uses);
            addOperandUse(instruction.right, uses);
        }
        definitions.insert(instruction.destination);
    }
    else if (instruction.op == Op::JumpIfZero)
    {
        addOperandUse(instruction.left, uses);
    }
}

void eliminateDeadCode(Program& program)
{
    const std::vector<BasicBlock> blocks = buildControlFlowGraph(program);
    if (blocks.empty())
    {
        return;
    }

    const std::vector<bool> reachable = findReachable(blocks);
    std::vector<std::set<std::string>> blockUses(blocks.size());
    std::vector<std::set<std::string>> blockDefinitions(blocks.size());
    std::vector<std::set<std::string>> liveIn(blocks.size());
    std::vector<std::set<std::string>> liveOut(blocks.size());

    for (std::size_t blockIndex = 0; blockIndex < blocks.size(); ++blockIndex)
    {
        if (!reachable[blockIndex])
        {
            continue;
        }
        for (std::size_t index = blocks[blockIndex].begin;
             index < blocks[blockIndex].end; ++index)
        {
            std::set<std::string> uses;
            std::set<std::string> definitions;
            instructionUseDef(program.instructions[index], uses, definitions);
            for (const std::string& use : uses)
            {
                if (blockDefinitions[blockIndex].find(use) ==
                    blockDefinitions[blockIndex].end())
                {
                    blockUses[blockIndex].insert(use);
                }
            }
            blockDefinitions[blockIndex].insert(
                definitions.begin(), definitions.end());
        }
    }

    bool changed = true;
    while (changed)
    {
        changed = false;
        for (std::size_t reverse = blocks.size(); reverse > 0; --reverse)
        {
            const std::size_t blockIndex = reverse - 1;
            if (!reachable[blockIndex])
            {
                continue;
            }

            std::set<std::string> nextOut;
            for (std::size_t successor : blocks[blockIndex].successors)
            {
                nextOut.insert(liveIn[successor].begin(),
                               liveIn[successor].end());
            }

            std::set<std::string> nextIn = blockUses[blockIndex];
            for (const std::string& value : nextOut)
            {
                if (blockDefinitions[blockIndex].find(value) ==
                    blockDefinitions[blockIndex].end())
                {
                    nextIn.insert(value);
                }
            }

            if (nextIn != liveIn[blockIndex] ||
                nextOut != liveOut[blockIndex])
            {
                liveIn[blockIndex] = std::move(nextIn);
                liveOut[blockIndex] = std::move(nextOut);
                changed = true;
            }
        }
    }

    std::vector<std::vector<bool>> keep(blocks.size());
    for (std::size_t blockIndex = 0; blockIndex < blocks.size(); ++blockIndex)
    {
        keep[blockIndex].assign(
            blocks[blockIndex].end - blocks[blockIndex].begin, true);
        if (!reachable[blockIndex])
        {
            continue;
        }

        std::set<std::string> live = liveOut[blockIndex];
        for (std::size_t reverse = blocks[blockIndex].end;
             reverse > blocks[blockIndex].begin; --reverse)
        {
            const std::size_t index = reverse - 1;
            const Instruction& instruction = program.instructions[index];
            if (writesDestination(instruction))
            {
                const bool hasSideEffect = instruction.op == Op::Divide;
                if (!hasSideEffect &&
                    live.find(instruction.destination) == live.end())
                {
                    keep[blockIndex][index - blocks[blockIndex].begin] = false;
                    continue;
                }

                live.erase(instruction.destination);
            }

            std::set<std::string> uses;
            std::set<std::string> definitions;
            instructionUseDef(instruction, uses, definitions);
            live.insert(uses.begin(), uses.end());
        }
    }

    std::vector<Instruction> instructions;
    for (std::size_t blockIndex = 0; blockIndex < blocks.size(); ++blockIndex)
    {
        if (!reachable[blockIndex])
        {
            continue;
        }
        for (std::size_t index = blocks[blockIndex].begin;
             index < blocks[blockIndex].end; ++index)
        {
            if (keep[blockIndex][index - blocks[blockIndex].begin])
            {
                instructions.push_back(program.instructions[index]);
            }
        }
    }
    program.instructions = std::move(instructions);
}

void removeUnusedSymbols(Program& program)
{
    std::unordered_set<std::string> used;
    for (const Instruction& instruction : program.instructions)
    {
        if (writesDestination(instruction))
        {
            used.insert(instruction.destination);
        }
        if (instruction.left.kind == OperandKind::Variable)
        {
            used.insert(instruction.left.value);
        }
        if (instruction.right.kind == OperandKind::Variable)
        {
            used.insert(instruction.right.value);
        }
    }

    for (auto symbol = program.symbols.begin();
         symbol != program.symbols.end();)
    {
        if (used.find(symbol->first) == used.end())
        {
            symbol = program.symbols.erase(symbol);
        }
        else
        {
            ++symbol;
        }
    }
}

}

Program Optimizer2::optimize(const Program& input) const
{
    Program output = input;
    removeUnreachableBlocks(output);
    eliminateCommonSubexpressions(output);
    eliminateDeadCode(output);
    removeUnreachableBlocks(output);
    removeUnusedSymbols(output);
    return output;
}

}
}
