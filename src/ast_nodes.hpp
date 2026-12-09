#pragma once
#include <string>
#include <vector>
#include <memory>

namespace citu
{

// Stores the location of a construct in the source code.
struct SourceLocation
{
    int line = 1;
    int column = 1;
};

// Every AST node has a source location.
struct ASTNode
{
    SourceLocation location;

    virtual ~ASTNode() = default;
};

// All supported Citu data types.
enum class DataType
{
    Int16,
    Int32,
    UInt16,
    UInt32,
    Char
};

// Arithmetic operators.
enum class BinaryOperator
{
    Add,
    Subtract,
    Multiply,
    Divide
};

// Base class for all expressions.
struct Expression : ASTNode
{
    virtual ~Expression() = default;
};

// Represents a variable reference, e.g. age.
struct VariableExpression : Expression
{
    std::string name;
};

// Represents an integer literal, e.g. 100.
struct IntegerLiteralExpression : Expression
{
    std::string value;
};

// Represents a character literal, e.g. 'A'.
struct CharacterLiteralExpression : Expression
{
    std::string value;
};

// Represents a binary expression, e.g. a + b.
struct BinaryExpression : Expression
{
    BinaryOperator op;

    std::unique_ptr<Expression> left;
    std::unique_ptr<Expression> right;
};

// Base class for all statements.
struct Statement : ASTNode
{
    virtual ~Statement() = default;
};

// Represents a declaration, e.g. int32 age.
struct DeclarationStatement : Statement
{
    DataType declaredType;
    std::string name;
};

// Represents an assignment, e.g. age medalo 20.
struct AssignmentStatement : Statement
{
    std::string name;
    std::unique_ptr<Expression> expression;
};

// Represents a block, e.g. shuru ... khtm.
struct BlockStatement : Statement
{
    std::vector<std::unique_ptr<Statement>> statements;
};

// Represents a jabtak loop.
struct WhileStatement : Statement
{
    std::unique_ptr<Expression> condition;
    std::unique_ptr<BlockStatement> body;
};

// Represents the complete Citu program.
struct Program : ASTNode
{
    std::vector<std::unique_ptr<Statement>> statements;
};

} 
