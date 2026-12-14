#include "code_generator.hpp"
#include "dos_executable_builder.hpp"
#include "intermediate_code.hpp"
#include "ir_ast_lowerer.hpp"
#include "lexer.hpp"
#include "optimizer1.hpp"
#include "optimizer2.hpp"
#include "parser.hpp"
#include "semantic_analyzer.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{

void printUsage(std::ostream& output)
{
    output << "Usage: citu-compiler <input.citu> "
              "[-o <output.asm|output.exe>] [--exe] "
              "[--assembler <ml.exe>] [--linker <wlink.exe>] "
              "[--dump-ir <prefix>]\n";
}

bool hasExeExtension(const std::filesystem::path& path)
{
    std::string extension = path.extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char character)
                   {
                       return static_cast<char>(std::tolower(character));
                   });
    return extension == ".exe";
}

std::string readSource(const std::filesystem::path& inputPath)
{
    std::ifstream input(inputPath, std::ios::binary);
    if (!input)
    {
        throw std::runtime_error("cannot open input file '" +
                                 inputPath.string() + "'.");
    }

    std::ostringstream source;
    source << input.rdbuf();
    if (input.bad())
    {
        throw std::runtime_error("failed while reading input file '" +
                                 inputPath.string() + "'.");
    }

    return source.str();
}

void writeTextFile(const std::filesystem::path& outputPath,
                   const std::string& text)
{
    std::ofstream output(outputPath, std::ios::binary);
    if (!output)
    {
        throw std::runtime_error("cannot open output file '" +
                                 outputPath.string() + "'.");
    }

    output << text;
    output.flush();
    if (!output)
    {
        throw std::runtime_error("failed while writing output file '" +
                                 outputPath.string() + "'.");
    }
}

}

int main(int argc, char* argv[])
{
    if (argc < 2)
    {
        printUsage(std::cerr);
        return 2;
    }

    try
    {
        const std::filesystem::path inputPath(argv[1]);
        std::optional<std::filesystem::path> requestedOutput;
        std::optional<std::filesystem::path> irPrefix;
        std::optional<std::filesystem::path> assemblerPath;
        std::optional<std::filesystem::path> linkerPath;
        bool requestExecutable = false;
        for (int index = 2; index < argc; ++index)
        {
            const std::string option(argv[index]);
            if (option == "--exe")
            {
                if (requestExecutable)
                {
                    printUsage(std::cerr);
                    return 2;
                }
                requestExecutable = true;
                continue;
            }

            if ((option != "-o" && option != "--dump-ir" &&
                 option != "--assembler" && option != "--linker") ||
                index + 1 >= argc)
            {
                printUsage(std::cerr);
                return 2;
            }

            const std::filesystem::path value(argv[++index]);
            if (value.empty())
            {
                printUsage(std::cerr);
                return 2;
            }

            if (option == "-o")
            {
                if (requestedOutput.has_value())
                {
                    printUsage(std::cerr);
                    return 2;
                }
                requestedOutput = value;
            }
            else if (option == "--dump-ir")
            {
                if (irPrefix.has_value())
                {
                    printUsage(std::cerr);
                    return 2;
                }
                irPrefix = value;
            }
            else if (option == "--assembler")
            {
                if (assemblerPath.has_value())
                {
                    printUsage(std::cerr);
                    return 2;
                }
                assemblerPath = value;
            }
            else
            {
                if (linkerPath.has_value())
                {
                    printUsage(std::cerr);
                    return 2;
                }
                linkerPath = value;
            }
        }

        const bool executableOutput =
            requestExecutable ||
            (requestedOutput.has_value() &&
             hasExeExtension(*requestedOutput));
        if (executableOutput && requestedOutput.has_value() &&
            !hasExeExtension(*requestedOutput))
        {
            throw std::runtime_error(
                "DOS executable output must use the .exe extension.");
        }
        if (!executableOutput &&
            (assemblerPath.has_value() || linkerPath.has_value()))
        {
            throw std::runtime_error(
                "--assembler and --linker can only be used with --exe.");
        }

        std::filesystem::path outputPath = requestedOutput.value_or(inputPath);
        if (!requestedOutput.has_value())
        {
            outputPath.replace_extension(executableOutput ? ".exe" : ".asm");
        }
        const std::filesystem::path assemblyPath = [&]()
        {
            std::filesystem::path path = outputPath;
            if (executableOutput)
            {
                path.replace_extension(".asm");
            }
            return path;
        }();
        const std::filesystem::path objectPath = [&]()
        {
            std::filesystem::path path = outputPath;
            if (executableOutput)
            {
                path.replace_extension(".obj");
            }
            return path;
        }();

        auto normalizedPath = [](const std::filesystem::path& path)
        {
            return std::filesystem::absolute(path).lexically_normal();
        };
        std::vector<std::filesystem::path> outputFiles = {outputPath};
        if (executableOutput)
        {
            outputFiles.push_back(assemblyPath);
            outputFiles.push_back(objectPath);
        }
        for (std::size_t index = 0; index < outputFiles.size(); ++index)
        {
            if (normalizedPath(inputPath) == normalizedPath(outputFiles[index]))
            {
                throw std::runtime_error(
                    "input and output paths must refer to different files.");
            }
            for (std::size_t previous = 0; previous < index; ++previous)
            {
                if (normalizedPath(outputFiles[index]) ==
                    normalizedPath(outputFiles[previous]))
                {
                    throw std::runtime_error(
                        "output, assembly, and object paths must be distinct.");
                }
            }
        }

        Lexer lexer(readSource(inputPath));
        citu::Parser parser(lexer.tokenize());
        std::unique_ptr<citu::Program> program = parser.parse();

        citu::SemanticAnalyzer analyzer;
        analyzer.analyze(*program);

        citu::ir::Generator irGenerator;
        citu::ir::Program unoptimized = irGenerator.generate(*program);
        citu::ir::Program optimized1 =
            citu::ir::Optimizer1{}.optimize(unoptimized);
        citu::ir::Program optimized2 =
            citu::ir::Optimizer2{}.optimize(optimized1);

        std::unique_ptr<citu::Program> optimizedProgram =
            citu::ir::AstLowerer{}.lower(optimized2);
        citu::CodeGenerator codeGenerator;
        const std::string assembly =
            codeGenerator.generate(*optimizedProgram);

        std::optional<citu::toolchain::DosToolchain> toolchain;
        if (executableOutput)
        {
            toolchain = citu::toolchain::resolveDosToolchain(
                assemblerPath, linkerPath);
        }

        if (irPrefix.has_value())
        {
            const std::string prefix = irPrefix->string();
            const std::filesystem::path paths[] = {
                std::filesystem::path(prefix + ".unoptimized.tac"),
                std::filesystem::path(prefix + ".optimized1.tac"),
                std::filesystem::path(prefix + ".optimized2.tac")};
            for (std::size_t index = 0; index < 3; ++index)
            {
                if (normalizedPath(paths[index]) == normalizedPath(inputPath))
                {
                    throw std::runtime_error(
                        "TAC dump paths must not overwrite the source.");
                }
                for (const std::filesystem::path& outputFile : outputFiles)
                {
                    if (normalizedPath(paths[index]) ==
                        normalizedPath(outputFile))
                    {
                        throw std::runtime_error(
                            "TAC dump paths must not overwrite compiler "
                            "outputs.");
                    }
                }
                for (std::size_t previous = 0; previous < index; ++previous)
                {
                    if (normalizedPath(paths[index]) ==
                        normalizedPath(paths[previous]))
                    {
                        throw std::runtime_error(
                            "TAC dump paths must be distinct.");
                    }
                }
            }
            writeTextFile(paths[0], citu::ir::format(unoptimized));
            writeTextFile(paths[1], citu::ir::format(optimized1));
            writeTextFile(paths[2], citu::ir::format(optimized2));
        }

        if (executableOutput)
        {
            writeTextFile(assemblyPath, assembly);
            citu::toolchain::buildDosExecutable(
                assemblyPath, objectPath, outputPath, *toolchain);
        }
        else
        {
            writeTextFile(outputPath, assembly);
        }

        std::cout << "Generated " << outputPath.string() << '\n';
        if (executableOutput)
        {
            std::cout << "Kept " << assemblyPath.string() << " and "
                      << objectPath.string() << '\n';
        }
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << "citu-compiler: " << error.what() << '\n';
        return 1;
    }
}
