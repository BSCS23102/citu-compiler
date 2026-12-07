
#pragma once
#include <string>

// Every possible kind of token in the Citu language.
enum class TokenType
{
    // Keywords
    KeywordJabtak,
    KeywordShuru,
    KeywordKhtm,
    KeywordMedalo,

    // Data types
    TypeInt16,
    TypeInt32,
    TypeUint16,
    TypeUint32,
    TypeChar,

    // Identifiers and literals
    Identifier,
    IntegerLiteral,
    CharacterLiteral,

    // Arithmetic operators
    Plus,
    Minus,
    Multiply,
    Divide,

    // Parentheses
    LeftParen,
    RightParen,

    // End of input
    EndOfFile
};

// Represents one token found in the source code.
struct Token
{
    TokenType type;
    std::string lexeme;
    int line;
    int column;
};

// Returns the specific token name.
inline std::string tokenTypeName(TokenType type)
{
    switch (type)
    {
        case TokenType::KeywordJabtak: return "JABTAK";
        case TokenType::KeywordShuru: return "SHURU";
        case TokenType::KeywordKhtm: return "KHTM";
        case TokenType::KeywordMedalo: return "MEDALO";

        case TokenType::TypeInt16: return "INT16";
        case TokenType::TypeInt32: return "INT32";
        case TokenType::TypeUint16: return "UINT16";
        case TokenType::TypeUint32: return "UINT32";
        case TokenType::TypeChar: return "CHAR";

        case TokenType::Identifier: return "IDENTIFIER";
        case TokenType::IntegerLiteral: return "INTEGER_LITERAL";
        case TokenType::CharacterLiteral: return "CHARACTER_LITERAL";

        case TokenType::Plus: return "PLUS";
        case TokenType::Minus: return "MINUS";
        case TokenType::Multiply: return "MULTIPLY";
        case TokenType::Divide: return "DIVIDE";

        case TokenType::LeftParen: return "LEFT_PAREN";
        case TokenType::RightParen: return "RIGHT_PAREN";

        case TokenType::EndOfFile: return "EOF";
    }

    return "UNKNOWN";
}

// Returns the broader category used in Phase 1 documentation.
inline std::string tokenCategoryName(TokenType type)
{
    switch (type)
    {
        case TokenType::KeywordJabtak:
        case TokenType::KeywordShuru:
        case TokenType::KeywordKhtm:
        case TokenType::KeywordMedalo:
            return "KEYWORD";

        case TokenType::TypeInt16:
        case TokenType::TypeInt32:
        case TokenType::TypeUint16:
        case TokenType::TypeUint32:
        case TokenType::TypeChar:
            return "TYPE";

        case TokenType::Identifier:
            return "ID";

        case TokenType::IntegerLiteral:
            return "INT_LITERAL";

        case TokenType::CharacterLiteral:
            return "CHAR_LITERAL";

        case TokenType::EndOfFile:
            return "EOF";

        default:
            return "SYMBOL";
    }
}
