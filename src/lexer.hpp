#pragma once

#include <string>
#include <vector>
#include "token.hpp"

class Lexer
{
private:
    // Original Citu source code
    std::string source;

    // Current reading position
    size_t start;
    size_t current;

    // Current source location
    int line;
    int column;

    // Starting location of the current token
    int tokenStartLine;
    int tokenStartColumn;

    // Generated tokens
    std::vector<Token> tokens;

    // Read and recognize tokens
    void scanToken();
    void scanIdentifier();
    void scanNumber();
    void scanCharacter();

    // Character-reading helpers
    char advance();
    char peek();
    char peekNext();
    bool match(char expected);
    bool isAtEnd();

    // Character classification
    bool isAlpha(char c);
    bool isDigit(char c);
    bool isAlphaNumeric(char c);

    // Ignore spaces, tabs and newlines
    void skipWhitespace();

    // Create and store a token
    void addToken(TokenType type);

    // Report lexical errors
    void throwError(const std::string& message);

public:
    // Constructor: receives source code
    explicit Lexer(const std::string& sourceCode);

    // Main function: converts source code into tokens
    std::vector<Token> tokenize();
};

