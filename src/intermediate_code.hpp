#pragma once

#include "ast_nodes.hpp"

#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace citu
{
namespace ir
{

enum class OperandKind
{
    Variable,
    IntegerLiteral,
    CharacterLiteral
};

struct Operand
{
    OperandKind kind;
    std::string value;
    DataType type;
};

enum class Op
{
    Copy,
    Add,
    Subtract,
    Multiply,
    Divide,
    Label,
    Jump,
    JumpIfZero
};

struct Instruction
{
    Op op;
    std::string destination;
    Operand left;
    Operand right;
    std::string target;
    DataType resultType = DataType::Int32;
};

struct Symbol
{
    std::string sourceName;
    DataType type;
    bool temporary;
};

struct Program
{
    std::vector<Instruction> instructions;
    std::map<std::string, Symbol> symbols;
};

class Generator
{
private:
    Program program;
    std::vector<std::unordered_map<std::string, std::string>> scopes;
    unsigned int nextVariable = 0;
    unsigned int nextTemporary = 0;
    unsigned int nextLabel = 0;

    void enterScope();
    void exitScope();
    std::string declareVariable(const DeclarationStatement& declaration);
    std::string resolveVariable(const std::string& name) const;
    std::string newTemporary(DataType type);
    std::string newLabel();
    DataType expressionType(const Expression& expression) const;
    Operand lowerExpression(const Expression& expression);
    void lowerBlock(const BlockStatement& block);
    void lowerStatement(const Statement& statement);

public:
    Program generate(const citu::Program& source);
};

std::string dataTypeName(DataType type);
std::string formatOperand(const Operand& operand);
std::string format(const Program& program);

}
}
