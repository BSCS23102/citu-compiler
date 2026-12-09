
#include "parser.hpp"

#include <utility>

namespace citu
{

Parser::Parser(const std::vector<Token>& inputTokens)
    : tokens(inputTokens), current(0)
{
    if (tokens.empty())
    {
        throw std::invalid_argument(
            "Parser error: Token list is empty."
        );
    }

    if (tokens.back().type != TokenType::EndOfFile)
    {
        throw std::invalid_argument(
            "Parser error: Token list must end with EOF."
        );
    }
}


// Token Navigation

const Token& Parser::peek() const
{
    return tokens[current];
}

const Token& Parser::previous() const
{
    return tokens[current - 1];
}

bool Parser::isAtEnd() const
{
    return peek().type == TokenType::EndOfFile;
}

const Token& Parser::advance()
{
    const Token& token = peek();

    if (!isAtEnd())
    {
        current++;
    }

    return token;
}

bool Parser::check(TokenType type) const
{
    return peek().type == type;
}

bool Parser::match(TokenType type)
{
    if (check(type))
    {
        advance();
        return true;
    }

    return false;
}

const Token& Parser::consume(
    TokenType type,
    const std::string& message
)
{
    if (check(type))
    {
        return advance();
    }

    throwError(message);
}


// Error Handling


[[noreturn]] void Parser::throwError(
    const std::string& message
) const
{
    const Token& token = peek();

    throw std::runtime_error(
        "Syntax error at line " +
        std::to_string(token.line) +
        ", column " +
        std::to_string(token.column) +
        ": " + message +
        " (found '" + token.lexeme + "')"
    );
}


// Main Program Parser


std::unique_ptr<Program> Parser::parse()
{
    auto program = std::make_unique<Program>();

    // Parse statements until the end of the file.
    while (!isAtEnd())
    {
        program->statements.push_back(
            parseStatement()
        );
    }

    // Confirm that the complete input was consumed.
    consume(
        TokenType::EndOfFile,
        "Expected end of file."
    );

    return program;
}

// Statement Parser


std::unique_ptr<Statement> Parser::parseStatement()
{
    // Declaration: int32 age
    if (
        check(TokenType::TypeInt16) ||
        check(TokenType::TypeInt32) ||
        check(TokenType::TypeUint16) ||
        check(TokenType::TypeUint32) ||
        check(TokenType::TypeChar)
    )
    {
        return parseDeclaration();
    }

    // Assignment: age medalo 20
    if (check(TokenType::Identifier))
    {
        return parseAssignment();
    }

    // While loop: jabtak (...)
    if (check(TokenType::KeywordJabtak))
    {
        return parseWhile();
    }

    // Block: shuru ... khtm
    if (check(TokenType::KeywordShuru))
    {
        return parseBlock();
    }

    throwError("Expected a valid Citu statement.");
}

// Declaration Parser

std::unique_ptr<DeclarationStatement>
Parser::parseDeclaration()
{
    const Token& typeToken = peek();

    DataType dataType = parseDataType();

    const Token& nameToken = consume(
        TokenType::Identifier,
        "Expected an identifier after the data type."
    );

    auto declaration =
        std::make_unique<DeclarationStatement>();

    declaration->declaredType = dataType;
    declaration->name = nameToken.lexeme;

    declaration->location = {
        typeToken.line,
        typeToken.column
    };

    return declaration;
}


// Assignment Parser


std::unique_ptr<AssignmentStatement>
Parser::parseAssignment()
{
    const Token& nameToken = consume(
        TokenType::Identifier,
        "Expected a variable name."
    );

    consume(
        TokenType::KeywordMedalo,
        "Expected 'medalo' after the variable name."
    );

    auto expression = parseExpression();

    auto assignment =
        std::make_unique<AssignmentStatement>();

    assignment->name = nameToken.lexeme;
    assignment->expression = std::move(expression);

    assignment->location = {
        nameToken.line,
        nameToken.column
    };

    return assignment;
}


// While Loop Parse

std::unique_ptr<WhileStatement>
Parser::parseWhile()
{
    const Token& whileToken = consume(
        TokenType::KeywordJabtak,
        "Expected 'jabtak'."
    );

    consume(
        TokenType::LeftParen,
        "Expected '(' after 'jabtak'."
    );

    auto condition = parseExpression();

    consume(
        TokenType::RightParen,
        "Expected ')' after the loop condition."
    );

    auto body = parseBlock();

    auto whileStatement =
        std::make_unique<WhileStatement>();

    whileStatement->condition = std::move(condition);
    whileStatement->body = std::move(body);

    whileStatement->location = {
        whileToken.line,
        whileToken.column
    };

    return whileStatement;
}


// Block Parser


std::unique_ptr<BlockStatement>
Parser::parseBlock()
{
    const Token& startToken = consume(
        TokenType::KeywordShuru,
        "Expected 'shuru' to begin a block."
    );

    auto block = std::make_unique<BlockStatement>();

    block->location = {
        startToken.line,
        startToken.column
    };

    // Read statements until 'khtm' is encountered.
    while (
        !check(TokenType::KeywordKhtm) &&
        !isAtEnd()
    )
    {
        block->statements.push_back(
            parseStatement()
        );
    }

    consume(
        TokenType::KeywordKhtm,
        "Expected 'khtm' to close the block."
    );

    return block;
}


// Expression Parser

// Handles addition and subtraction.
// These have lower precedence than multiplication
// and division.

std::unique_ptr<Expression> Parser::parseExpression()
{
    auto expression = parseTerm();

    while (
        check(TokenType::Plus) ||
        check(TokenType::Minus)
    )
    {
        const Token& operatorToken = advance();

        BinaryOperator op =
            operatorToken.type == TokenType::Plus
                ? BinaryOperator::Add
                : BinaryOperator::Subtract;

        auto right = parseTerm();

        auto binary =
            std::make_unique<BinaryExpression>();

        binary->op = op;
        binary->left = std::move(expression);
        binary->right = std::move(right);

        binary->location = {
            operatorToken.line,
            operatorToken.column
        };

        expression = std::move(binary);
    }

    return expression;
}

// Term Parser


// Handles multiplication and division.
// These have higher precedence than addition
// and subtraction.

std::unique_ptr<Expression> Parser::parseTerm()
{
    auto expression = parsePrimary();

    while (
        check(TokenType::Multiply) ||
        check(TokenType::Divide)
    )
    {
        const Token& operatorToken = advance();

        BinaryOperator op =
            operatorToken.type == TokenType::Multiply
                ? BinaryOperator::Multiply
                : BinaryOperator::Divide;

        auto right = parsePrimary();

        auto binary =
            std::make_unique<BinaryExpression>();

        binary->op = op;
        binary->left = std::move(expression);
        binary->right = std::move(right);

        binary->location = {
            operatorToken.line,
            operatorToken.column
        };

        expression = std::move(binary);
    }

    return expression;
}


// Primary Expression Parser


// Handles:
// - Variable names
// - Integer literals
// - Character literals
// - Parenthesized expressions

std::unique_ptr<Expression> Parser::parsePrimary()
{
    // Variable: age
    if (check(TokenType::Identifier))
    {
        const Token& token = advance();

        auto variable =
            std::make_unique<VariableExpression>();

        variable->name = token.lexeme;

        variable->location = {
            token.line,
            token.column
        };

        return variable;
    }

    // Integer literal: 100
    if (check(TokenType::IntegerLiteral))
    {
        const Token& token = advance();

        auto literal =
            std::make_unique<IntegerLiteralExpression>();

        literal->value = token.lexeme;

        literal->location = {
            token.line,
            token.column
        };

        return literal;
    }

    // Character literal: 'A'
    if (check(TokenType::CharacterLiteral))
    {
        const Token& token = advance();

        auto literal =
            std::make_unique<CharacterLiteralExpression>();

        literal->value = token.lexeme;

        literal->location = {
            token.line,
            token.column
        };

        return literal;
    }

    // Parenthesized expression: (a + b)
    if (match(TokenType::LeftParen))
    {
        auto expression = parseExpression();

        consume(
            TokenType::RightParen,
            "Expected ')' after the expression."
        );

        return expression;
    }

    throwError("Expected an expression.");
}


// Data Type Parser


DataType Parser::parseDataType()
{
    if (match(TokenType::TypeInt16))
    {
        return DataType::Int16;
    }

    if (match(TokenType::TypeInt32))
    {
        return DataType::Int32;
    }

    if (match(TokenType::TypeUint16))
    {
        return DataType::UInt16;
    }

    if (match(TokenType::TypeUint32))
    {
        return DataType::UInt32;
    }

    if (match(TokenType::TypeChar))
    {
        return DataType::Char;
    }

    throwError("Expected a valid Citu data type.");
}

} 
