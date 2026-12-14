#pragma once

#include "intermediate_code.hpp"

#include <memory>

namespace citu
{
namespace ir
{

class AstLowerer
{
private:
    const Program* input = nullptr;
    std::vector<std::unique_ptr<Statement>> declarations;
    unsigned int nextTypedConstant = 0;

    std::unique_ptr<Expression> makeOperandExpression(
        const Operand& operand,
        bool preserveType,
        std::vector<std::unique_ptr<Statement>>& prelude);
    std::unique_ptr<Statement> lowerInstruction(const Instruction& instruction);
    void lowerSimpleRange(
        std::size_t begin,
        std::size_t end,
        std::vector<std::unique_ptr<Statement>>& output);
    std::vector<std::unique_ptr<Statement>> lowerRange(
        std::size_t begin,
        std::size_t end);

public:
    std::unique_ptr<citu::Program> lower(const Program& source);
};

}
}
