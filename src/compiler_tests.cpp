#include "code_generator.hpp"
#include "intermediate_code.hpp"
#include "ir_ast_lowerer.hpp"
#include "lexer.hpp"
#include "optimizer1.hpp"
#include "optimizer2.hpp"
#include "parser.hpp"
#include "semantic_analyzer.hpp"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{

int testsRun = 0;
int testsFailed = 0;

void require(bool condition, const std::string& message)
{
    if (!condition)
    {
        throw std::runtime_error(message);
    }
}

std::unique_ptr<citu::Program> parseSource(const std::string& source)
{
    Lexer lexer(source);
    citu::Parser parser(lexer.tokenize());
    return parser.parse();
}

void expectSemanticError(const std::string& source,
                         const std::string& expectedMessage)
{
    auto program = parseSource(source);
    citu::SemanticAnalyzer analyzer;

    try
    {
        analyzer.analyze(*program);
    }
    catch (const std::runtime_error& error)
    {
        require(std::string(error.what()).find(expectedMessage) !=
                    std::string::npos,
                "Unexpected semantic error: " + std::string(error.what()));
        return;
    }

    throw std::runtime_error("Expected semantic error containing '" +
                             expectedMessage + "'.");
}

void testExamples()
{
    const std::vector<std::string> paths = {
        "examples/01_arithmetic.citu",
        "examples/02_countdown_sum.citu",
        "examples/03_nested_loops.citu",
        "examples/04_optimizer1_local.citu",
        "examples/05_optimizer1_strength.citu",
        "examples/06_optimizer2_global.citu"
    };

    for (const std::string& path : paths)
    {
        std::ifstream input(path);
        require(input.good(), "Could not open example: " + path);

        std::ostringstream source;
        source << input.rdbuf();

        auto program = parseSource(source.str());
        citu::SemanticAnalyzer analyzer;
        analyzer.analyze(*program);

        citu::CodeGenerator generator;
        const std::string assembly = generator.generate(*program);
        require(assembly.find(".MODEL SMALL") != std::string::npos,
                "Missing MASM/TASM model directive for " + path);
        require(assembly.find("END start") != std::string::npos,
                "Missing assembly entry point for " + path);
    }
}

void testSemanticErrors()
{
    expectSemanticError("int32 value\nvalue medalo missing\n",
                        "Undeclared variable 'missing'.");
    expectSemanticError("int32 value\nuint16 value\n",
                        "Duplicate declaration");
    expectSemanticError("uint16 value\nvalue medalo 65536\n",
                        "outside the range");
    expectSemanticError("char letter\nint32 result\nresult medalo letter + 1\n",
                        "Character values cannot be used");
    expectSemanticError(
        "int32 outer\njabtak (outer)\nshuru\nint32 inner\nkhtm\n"
        "inner medalo 1\n",
        "Undeclared variable 'inner'.");
}

void testConstantFolding()
{
    auto program = parseSource("int32 result\nresult medalo 2 + 3\n");
    citu::SemanticAnalyzer analyzer;
    analyzer.analyze(*program);

    citu::CodeGenerator generator;
    const std::string assembly = generator.generate(*program);
    require(assembly.find("mov ax, 5") != std::string::npos,
            "Constant expression was not folded to 5.");
    require(assembly.find("    add ax,") == std::string::npos,
            "Folded expression still emits an addition instruction.");
}

void testVariableArithmeticAndDivision()
{
    auto program = parseSource(
        "int32 left\nint32 right\nint32 result\n"
        "left medalo 2\nright medalo 3\n"
        "result medalo left + right\n");
    citu::SemanticAnalyzer analyzer;
    analyzer.analyze(*program);

    citu::CodeGenerator generator;
    const std::string arithmeticAssembly = generator.generate(*program);
    require(arithmeticAssembly.find("    add ax, __tmp") != std::string::npos,
            "Variable addition instruction was not generated.");

    auto divisionProgram = parseSource(
        "int32 left\nint32 right\nint32 result\n"
        "left medalo 20\nright medalo 4\n"
        "result medalo left / right\n");
    analyzer.analyze(*divisionProgram);

    const std::string divisionAssembly = generator.generate(*divisionProgram);
    require(divisionAssembly.find("call __sdiv32") != std::string::npos,
            "Signed division helper call was not generated.");
    require(divisionAssembly.find("__sdiv32:") != std::string::npos,
            "Signed division helper body was not generated.");
}

void testIntermediateCodeAndLocalOptimizer()
{
    auto program = parseSource(
        "int32 source\nint32 copied\nint32 result\n"
        "source medalo 5 + 3\n"
        "copied medalo source\n"
        "result medalo copied + 0\n");
    citu::SemanticAnalyzer analyzer;
    analyzer.analyze(*program);

    citu::ir::Generator generator;
    const citu::ir::Program unoptimized = generator.generate(*program);
    const std::string inputText = citu::ir::format(unoptimized);
    require(inputText.find("# Citu TAC v1") != std::string::npos,
            "TAC format header is missing.");
    require(inputText.find("t0 = 5 + 3") != std::string::npos,
            "AST was not lowered to three-address code.");

    citu::ir::Optimizer1 optimizer;
    const citu::ir::Program optimized = optimizer.optimize(unoptimized);
    const std::string outputText = citu::ir::format(optimized);
    require(outputText.find("t0 = 8") != std::string::npos,
            "Optimizer 1 did not fold a constant expression.");
    require(outputText.find("v1 = 8") != std::string::npos,
            "Optimizer 1 did not propagate a constant.");
    require(outputText.find(" + ") == std::string::npos,
            "Optimizer 1 did not simplify the zero identity.");
}

void testOptimizerOneStrengthReduction()
{
    auto program = parseSource(
        "int16 value\nint32 result\n"
        "result medalo value * 2\n");
    citu::SemanticAnalyzer analyzer;
    analyzer.analyze(*program);

    citu::ir::Generator generator;
    const citu::ir::Program unoptimized = generator.generate(*program);
    citu::ir::Optimizer1 optimizer;
    const citu::ir::Program optimized = optimizer.optimize(unoptimized);

    auto instruction = std::find_if(
        optimized.instructions.begin(), optimized.instructions.end(),
        [](const citu::ir::Instruction& candidate)
        {
            return candidate.op == citu::ir::Op::Add;
        });
    require(instruction != optimized.instructions.end(),
            "Multiplication by two was not strength-reduced.");
    require(instruction->left.kind == citu::ir::OperandKind::Variable &&
                instruction->right.kind == citu::ir::OperandKind::Variable &&
                instruction->left.value == instruction->right.value,
            "Strength reduction did not produce x + x.");
    require(instruction->right.type == citu::DataType::Int32,
            "Strength reduction did not preserve the promoted result type.");

    auto lowered = citu::ir::AstLowerer{}.lower(optimized);
    citu::CodeGenerator codeGenerator;
    const std::string assembly = codeGenerator.generate(*lowered);
    require(assembly.find("END start") != std::string::npos,
            "Strength-reduced TAC did not reach the assembly backend.");
}

void testOptimizerPreservesDivisionSemantics()
{
    auto program = parseSource(
        "int32 dividend\nint32 divisor\nint32 quotient\n"
        "dividend medalo 1\ndivisor medalo 0\n"
        "quotient medalo dividend / divisor\n");
    citu::SemanticAnalyzer analyzer;
    analyzer.analyze(*program);

    citu::ir::Generator generator;
    citu::ir::Program intermediate = generator.generate(*program);
    intermediate = citu::ir::Optimizer1{}.optimize(intermediate);

    const auto division = std::find_if(
        intermediate.instructions.begin(), intermediate.instructions.end(),
        [](const citu::ir::Instruction& instruction)
        {
            return instruction.op == citu::ir::Op::Divide;
        });
    require(division != intermediate.instructions.end() &&
                division->left.value == "1" && division->right.value == "0",
            "Optimizer 1 incorrectly folded division by zero.");

    intermediate = citu::ir::Optimizer2{}.optimize(intermediate);
    require(std::any_of(
                intermediate.instructions.begin(),
                intermediate.instructions.end(),
                [](const citu::ir::Instruction& instruction)
                {
                    return instruction.op == citu::ir::Op::Divide;
                }),
            "Optimizer 2 removed a division that can terminate with an error.");
}

void testOptimizerFoldsSignedDivision()
{
    auto program = parseSource(
        "int32 result\nresult medalo (0 - 7) / 2\n");
    citu::SemanticAnalyzer analyzer;
    analyzer.analyze(*program);

    citu::ir::Generator generator;
    const citu::ir::Program intermediate = generator.generate(*program);
    const citu::ir::Program optimized =
        citu::ir::Optimizer1{}.optimize(intermediate);
    const std::string text = citu::ir::format(optimized);
    require(text.find("= 4294967293") != std::string::npos,
            "Signed constant division did not truncate toward zero.");
}

void testOptimizersReduceTacSize()
{
    const std::string source =
        "int32 seed\nint32 copied\nint32 total\n"
        "seed medalo 5 + 3\n"
        "copied medalo seed\n"
        "total medalo copied + 0\n"
        "jabtak (total)\nshuru\n"
        "total medalo total - 1\n"
        "khtm\n";
    auto program = parseSource(source);
    citu::SemanticAnalyzer analyzer;
    analyzer.analyze(*program);

    citu::ir::Generator generator;
    const citu::ir::Program unoptimized = generator.generate(*program);
    const citu::ir::Program optimized1 =
        citu::ir::Optimizer1{}.optimize(unoptimized);
    const citu::ir::Program optimized2 =
        citu::ir::Optimizer2{}.optimize(optimized1);

    const std::size_t unoptimizedSize =
        citu::ir::format(unoptimized).size();
    const std::size_t optimized1Size =
        citu::ir::format(optimized1).size();
    const std::size_t optimized2Size =
        citu::ir::format(optimized2).size();
    require(optimized1Size < unoptimizedSize,
            "Optimizer 1 did not reduce TAC size for the local example.");
    require(optimized2Size < optimized1Size,
            "Optimizer 2 did not reduce TAC size for the local example.");
}

void testOptimizerTwoGlobalCse()
{
    using namespace citu::ir;

    citu::ir::Program program;
    program.symbols.emplace(
        "x", citu::ir::Symbol{"x", citu::DataType::Int32, false});
    program.symbols.emplace(
        "y", citu::ir::Symbol{"y", citu::DataType::Int32, false});
    program.symbols.emplace(
        "condition",
        citu::ir::Symbol{"condition", citu::DataType::Int32, false});
    program.symbols.emplace("first",
                             citu::ir::Symbol{"", citu::DataType::Int32, true});
    program.symbols.emplace("second",
                             citu::ir::Symbol{"", citu::DataType::Int32, true});

    const Operand x{
        OperandKind::Variable, "x", citu::DataType::Int32};
    const Operand y{
        OperandKind::Variable, "y", citu::DataType::Int32};
    const Operand condition{
        OperandKind::Variable, "condition", citu::DataType::Int32};
    program.instructions = {
        {Op::Add, "first", x, y, "", citu::DataType::Int32},
        {Op::JumpIfZero, "", condition, {}, "Lexit", citu::DataType::Int32},
        {Op::Label, "", {}, {}, "Lbody", citu::DataType::Int32},
        {Op::Add, "second", x, y, "", citu::DataType::Int32},
        {Op::JumpIfZero, "", Operand{OperandKind::Variable, "second",
                                     citu::DataType::Int32},
         {}, "Lexit", citu::DataType::Int32},
        {Op::Label, "", {}, {}, "Lexit", citu::DataType::Int32}
    };

    Optimizer2 optimizer;
    const Program optimized = optimizer.optimize(program);
    bool reusedFirstResult = false;
    for (const Instruction& instruction : optimized.instructions)
    {
        if (instruction.op == Op::Copy &&
            instruction.destination == "second" &&
            instruction.left.kind == OperandKind::Variable &&
            instruction.left.value == "first")
        {
            reusedFirstResult = true;
        }
    }
    require(reusedFirstResult,
            "Optimizer 2 did not reuse a dominating expression across blocks.");
}

void testOptimizerTwoDeadAndUnreachableCode()
{
    using namespace citu::ir;

    citu::ir::Program program;
    program.symbols.emplace(
        "dead", citu::ir::Symbol{"", citu::DataType::Int32, true});
    program.symbols.emplace(
        "also_dead", citu::ir::Symbol{"", citu::DataType::Int32, true});
    program.symbols.emplace(
        "value", citu::ir::Symbol{"", citu::DataType::Int32, true});
    program.instructions = {
        {Op::Jump, "", {}, {}, "Llive", citu::DataType::Int32},
        {Op::Copy, "dead",
         Operand{OperandKind::IntegerLiteral, "7", citu::DataType::Int32},
         {}, "", citu::DataType::Int32},
        {Op::Label, "", {}, {}, "Llive", citu::DataType::Int32},
        {Op::Copy, "also_dead",
         Operand{OperandKind::IntegerLiteral, "9", citu::DataType::Int32},
         {}, "", citu::DataType::Int32}
    };

    Optimizer2 optimizer;
    const Program optimized = optimizer.optimize(program);
    require(optimized.instructions.size() == 2 &&
                optimized.instructions[0].op == Op::Jump &&
                optimized.instructions[1].op == Op::Label,
            "Optimizer 2 did not remove dead and unreachable instructions.");
    require(optimized.symbols.empty(),
            "Optimizer 2 did not remove symbols no longer referenced.");
}

void testOptimizedExamples()
{
    const std::vector<std::string> paths = {
        "examples/01_arithmetic.citu",
        "examples/02_countdown_sum.citu",
        "examples/03_nested_loops.citu",
        "examples/04_optimizer1_local.citu",
        "examples/05_optimizer1_strength.citu",
        "examples/06_optimizer2_global.citu"
    };

    for (const std::string& path : paths)
    {
        std::ifstream input(path);
        require(input.good(), "Could not open example: " + path);
        std::ostringstream source;
        source << input.rdbuf();

        auto program = parseSource(source.str());
        citu::SemanticAnalyzer analyzer;
        analyzer.analyze(*program);

        citu::ir::Generator irGenerator;
        citu::ir::Program intermediate = irGenerator.generate(*program);
        intermediate = citu::ir::Optimizer1{}.optimize(intermediate);
        intermediate = citu::ir::Optimizer2{}.optimize(intermediate);

        auto optimizedProgram =
            citu::ir::AstLowerer{}.lower(intermediate);
        citu::CodeGenerator codeGenerator;
        const std::string assembly = codeGenerator.generate(*optimizedProgram);
        require(assembly.find(".MODEL SMALL") != std::string::npos,
                "Optimized example did not generate MASM/TASM assembly: " +
                    path);
        require(assembly.find("END start") != std::string::npos,
                "Optimized example has no assembly entry point: " + path);
    }
}

void runTest(const char* name, void (*test)())
{
    ++testsRun;
    try
    {
        test();
        std::cout << "[PASS] " << name << '\n';
    }
    catch (const std::exception& error)
    {
        ++testsFailed;
        std::cout << "[FAIL] " << name << ": " << error.what() << '\n';
    }
}

}

int main()
{
    runTest("examples parse, analyze, and generate assembly", testExamples);
    runTest("semantic analyzer rejects invalid programs", testSemanticErrors);
    runTest("constant arithmetic is folded", testConstantFolding);
    runTest("variable arithmetic and signed division generate code",
            testVariableArithmeticAndDivision);
    runTest("AST lowers to TAC and local optimizations work",
            testIntermediateCodeAndLocalOptimizer);
    runTest("Optimizer 1 performs strength reduction",
            testOptimizerOneStrengthReduction);
    runTest("optimizers preserve division-by-zero behavior",
            testOptimizerPreservesDivisionSemantics);
    runTest("Optimizer 1 folds signed division correctly",
            testOptimizerFoldsSignedDivision);
    runTest("optimizer passes reduce TAC size on the local example",
            testOptimizersReduceTacSize);
    runTest("Optimizer 2 performs global common-subexpression elimination",
            testOptimizerTwoGlobalCse);
    runTest("Optimizer 2 removes dead and unreachable code",
            testOptimizerTwoDeadAndUnreachableCode);
    runTest("optimized TAC generates assembly for all examples",
            testOptimizedExamples);

    std::cout << testsRun - testsFailed << '/' << testsRun
              << " test groups passed.\n";
    return testsFailed == 0 ? 0 : 1;
}
