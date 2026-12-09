#pragma once

#include <string>
#include <unordered_map>
#include <vector>

#include "ast_nodes.hpp"

namespace citu
{

// Generates 8086-compatible MASM/TASM assembly for a semantically valid AST.
class CodeGenerator
{
private:
    std::vector<std::string> dataLines;
    std::vector<std::string> codeLines;
    std::unordered_map<const DeclarationStatement*, std::string> declarationLabels;
    std::vector<std::unordered_map<std::string, std::string>> variableScopes;
    std::vector<std::unordered_map<std::string, DataType>> typeScopes;
    unsigned int nextVariable;
    unsigned int nextTemporary;
    unsigned int nextLabel;
    bool needsDivisionHelper;
    bool needsSignedDivisionHelper;

    std::string newTemporary();
    std::string newLabel(const std::string& prefix);
    void addCode(const std::string& line);
    void collectDeclarations(const std::vector<std::unique_ptr<Statement>>& statements);
    void collectDeclaration(const Statement& statement);
    void emitStatements(const std::vector<std::unique_ptr<Statement>>& statements,
                        bool createScope);
    void emitStatement(const Statement& statement);
    void emitBlock(const BlockStatement& block);
    std::string emitExpression(const Expression& expression);
    bool tryFoldConstant(const Expression& expression, unsigned int& value) const;
    DataType expressionType(const Expression& expression) const;
    const std::string& resolveVariable(const std::string& name) const;
    DataType resolveType(const std::string& name) const;
    void emitDivisionHelpers();

public:
    // Returns a complete MASM/TASM source file with a DOS executable entry point.
    std::string generate(const Program& program);
};

}
