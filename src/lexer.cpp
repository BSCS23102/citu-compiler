
#include "lexer.hpp"

#include <cctype>
#include <sstream>
#include <stdexcept>

// Constructor
Lexer::Lexer(const std::string& sourceCode)
    : source(sourceCode),
      start(0),
      current(0),
      line(1),
      column(1),
      tokenStartLine(1),
      tokenStartColumn(1)
{
}

// Checks whether we have reached the end of the source.
bool Lexer::isAtEnd()
{
    return current >= source.length();
}

// Reads the current character and moves forward.
char Lexer::advance()
{
    char c = source[current++];

    if (c == '\n')
    {
        line++;
        column = 1;
    }
    else
    {
        column++;
    }

    return c;
}

// Looks at the current character without consuming it.
char Lexer::peek()
{
    if (isAtEnd())
        return '\0';

    return source[current];
}

// Looks one character ahead.
char Lexer::peekNext()
{
    if (current + 1 >= source.length())
        return '\0';

    return source[current + 1];
}

// Consumes the current character only if it matches.
bool Lexer::match(char expected)
{
    if (isAtEnd() || source[current] != expected)
        return false;

    advance();
    return true;
}

// Checks for an alphabetic character or underscore.
bool Lexer::isAlpha(char c)
{
    return (c >= 'A' && c <= 'Z') ||
           (c >= 'a' && c <= 'z') ||
           c == '_';
}

// Checks for a decimal digit.
bool Lexer::isDigit(char c)
{
    return c >= '0' && c <= '9';
}

// Checks for a letter, digit or underscore.
bool Lexer::isAlphaNumeric(char c)
{
    return isAlpha(c) || isDigit(c);
}

// Skips spaces, tabs, carriage returns and newlines.
void Lexer::skipWhitespace()
{
    while (!isAtEnd())
    {
        char c = peek();

        if (c == ' ' || c == '\t' ||
            c == '\r' || c == '\n')
        {
            advance();
        }
        else
        {
            break;
        }
    }
}

// Creates a token using the current lexeme and its starting position.
void Lexer::addToken(TokenType type)
{
    std::string text = source.substr(start, current - start);

    tokens.push_back({
        type,
        text,
        tokenStartLine,
        tokenStartColumn
    });
}

// Reports a lexical error with its source location.
void Lexer::throwError(const std::string& message)
{
    std::ostringstream error;

    error << "Lexical Error at line "
          << tokenStartLine
          << ", column "
          << tokenStartColumn
          << ": "
          << message;

    throw std::runtime_error(error.str());
}

// Recognizes keywords, data types and identifiers.
void Lexer::scanIdentifier()
{
    while (isAlphaNumeric(peek()) && !isAtEnd())
    {
        advance();
    }

    std::string text = source.substr(start, current - start);

    if (text == "jabtak")
        addToken(TokenType::KeywordJabtak);

    else if (text == "shuru")
        addToken(TokenType::KeywordShuru);

    else if (text == "khtm")
        addToken(TokenType::KeywordKhtm);

    else if (text == "medalo")
        addToken(TokenType::KeywordMedalo);

    else if (text == "int16")
        addToken(TokenType::TypeInt16);

    else if (text == "int32")
        addToken(TokenType::TypeInt32);

    else if (text == "uint16")
        addToken(TokenType::TypeUint16);

    else if (text == "uint32")
        addToken(TokenType::TypeUint32);

    else if (text == "char")
        addToken(TokenType::TypeChar);

    else
        addToken(TokenType::Identifier);
}

// Recognizes non-negative decimal integer literals.
void Lexer::scanNumber()
{
    while (isDigit(peek()) && !isAtEnd())
    {
        advance();
    }

    std::string text = source.substr(start, current - start);

    // Phase 1 rule: 0 | [1-9][0-9]*
    // Therefore, numbers such as 007 are invalid.
    if (text.length() > 1 && text[0] == '0')
    {
        throwError("Leading zeros are not allowed in integer literals.");
    }

    addToken(TokenType::IntegerLiteral);
}

// Recognizes character literals and supported escape sequences.
void Lexer::scanCharacter()
{
    // Opening single quote has already been consumed.

    if (isAtEnd() || peek() == '\n' || peek() == '\r')
    {
        throwError("Unterminated character literal.");
    }

    if (peek() == '\'')
    {
        throwError("Empty character literals are not allowed.");
    }

    // Handle escape sequences.
    if (peek() == '\\')
    {
        advance(); // Consume backslash.

        if (isAtEnd())
        {
            throwError("Incomplete escape sequence.");
        }

        char escaped = advance();

        if (escaped != 'n' &&
            escaped != 't' &&
            escaped != '\'' &&
            escaped != '\\')
        {
            throwError("Unsupported escape sequence.");
        }
    }
    else
    {
        // Consume exactly one ordinary character.
        advance();
    }

    // A valid character literal must end with a quote.
    if (peek() != '\'')
    {
        throwError("Character literal must contain exactly one character.");
    }

    advance(); // Consume closing quote.

    addToken(TokenType::CharacterLiteral);
}

// Reads and recognizes one token.
void Lexer::scanToken()
{
    char c = advance();

    switch (c)
    {
        case '+':
            addToken(TokenType::Plus);
            break;

        case '-':
            addToken(TokenType::Minus);
            break;

        case '*':
            addToken(TokenType::Multiply);
            break;

        case '/':
            addToken(TokenType::Divide);
            break;

        case '(':
            addToken(TokenType::LeftParen);
            break;

        case ')':
            addToken(TokenType::RightParen);
            break;

        case '\'':
            scanCharacter();
            break;

        default:

            if (isAlpha(c))
            {
                scanIdentifier();
            }
            else if (isDigit(c))
            {
                scanNumber();
            }
            else
            {
                std::string message =
                    "Unexpected character: '";

                message += c;
                message += "'";

                throwError(message);
            }

            break;
    }
}

// Main lexer function.
std::vector<Token> Lexer::tokenize()
{
    // Clear old tokens if tokenize() is called again.
    tokens.clear();

    while (!isAtEnd())
    {
        // Ignore whitespace before starting a token.
        skipWhitespace();

        if (isAtEnd())
            break;

        // Remember the beginning of this token.
        start = current;
        tokenStartLine = line;
        tokenStartColumn = column;

        scanToken();
    }

    // Add EOF at the end of the token list.
    tokens.push_back({
        TokenType::EndOfFile,
        "",
        line,
        column
    });

    return tokens;
}
