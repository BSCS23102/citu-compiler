#pragma once

#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include "ast_nodes.hpp"

namespace citu
{

struct Symbol
{
    DataType type;
};

class SemanticAnalyzer
{
private:
    std::vector<std::unordered_map<std::string, Symbol>> scopes;

    void enterScope();
    void exitScope();

    bool declare(const std::string& name, DataType type,
                 const SourceLocation& location);

    const Symbol& resolve(const std::string& name,
                          const SourceLocation& location) const;

    DataType analyzeExpression(const Expression& expression);
    void analyzeStatement(const Statement& statement);
    void analyzeBlock(const BlockStatement& block);

    [[noreturn]] void throwSemanticError(const SourceLocation& location,
                                         const std::string& message) const;

    static bool isIntegerType(DataType type);
    static std::string dataTypeName(DataType type);

public:
    void analyze(const Program& program);
};

}
