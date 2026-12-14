#pragma once

#include <filesystem>
#include <optional>

namespace citu
{
namespace toolchain
{

struct DosToolchain
{
    std::filesystem::path assembler;
    std::filesystem::path linker;
};

DosToolchain resolveDosToolchain(
    const std::optional<std::filesystem::path>& assembler,
    const std::optional<std::filesystem::path>& linker);

void buildDosExecutable(const std::filesystem::path& assemblyPath,
                        const std::filesystem::path& objectPath,
                        const std::filesystem::path& executablePath,
                        const DosToolchain& toolchain);

}
}
