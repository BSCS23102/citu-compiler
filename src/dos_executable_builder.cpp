#include "dos_executable_builder.hpp"

#include <array>
#include <cerrno>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <process.h>
#else
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace citu
{
namespace toolchain
{
namespace
{

std::string environmentValue(const char* name)
{
#ifdef _WIN32
    char* value = nullptr;
    std::size_t length = 0;
    if (_dupenv_s(&value, &length, name) != 0 || value == nullptr)
    {
        return {};
    }

    std::string result(value);
    std::free(value);
    return result;
#else
    const char* value = std::getenv(name);
    return value == nullptr ? std::string{} : std::string(value);
#endif
}

bool isFile(const std::filesystem::path& path)
{
    std::error_code error;
    return std::filesystem::is_regular_file(path, error) && !error;
}

std::filesystem::path normalizedFilePath(
    const std::filesystem::path& path)
{
    if (!isFile(path))
    {
        throw std::runtime_error("tool executable not found: '" +
                                 path.string() + "'.");
    }

    return std::filesystem::absolute(path).lexically_normal();
}

std::filesystem::path withExecutableExtension(
    const std::filesystem::path& path)
{
#ifdef _WIN32
    if (!path.has_extension())
    {
        return std::filesystem::path(path.string() + ".exe");
    }
#endif
    return path;
}

std::optional<std::filesystem::path> findOnPath(
    const std::filesystem::path& executable)
{
    const std::string pathValue = environmentValue("PATH");
    if (pathValue.empty())
    {
        return std::nullopt;
    }

#ifdef _WIN32
    const char separator = ';';
#else
    const char separator = ':';
#endif

    const std::filesystem::path executableWithExtension =
        withExecutableExtension(executable);
    std::size_t start = 0;
    while (start <= pathValue.size())
    {
        const std::size_t end = pathValue.find(separator, start);
        const std::string directory = pathValue.substr(
            start, end == std::string::npos ? std::string::npos : end - start);
        const std::filesystem::path base = directory.empty()
            ? std::filesystem::current_path()
            : std::filesystem::path(directory);
        const std::filesystem::path candidate = base / executableWithExtension;
        if (isFile(candidate))
        {
            return std::filesystem::absolute(candidate).lexically_normal();
        }

        if (end == std::string::npos)
        {
            break;
        }
        start = end + 1;
    }

    return std::nullopt;
}

std::optional<std::filesystem::path> findWatcomLinker()
{
    std::vector<std::filesystem::path> roots;
    const std::string watcomRoot = environmentValue("WATCOM");
    if (!watcomRoot.empty())
    {
        roots.emplace_back(watcomRoot);
    }
#ifdef _WIN32
    roots.emplace_back("C:\\WATCOM");
#endif

    for (const std::filesystem::path& root : roots)
    {
        for (const char* directory : {"binnt", "binw"})
        {
            const std::filesystem::path candidate =
                root / directory / "wlink.exe";
            if (isFile(candidate))
            {
                return std::filesystem::absolute(candidate).lexically_normal();
            }
        }
    }

    return std::nullopt;
}

std::filesystem::path resolveTool(
    const std::optional<std::filesystem::path>& requested,
    const char* environmentVariable,
    const char* defaultName,
    bool searchWatcom)
{
    std::optional<std::filesystem::path> candidate = requested;
    if (!candidate.has_value())
    {
        const std::string configured =
            environmentValue(environmentVariable);
        if (!configured.empty())
        {
            candidate = configured;
        }
    }

    if (candidate.has_value())
    {
        const std::filesystem::path path = withExecutableExtension(*candidate);
        if (path.has_parent_path() || path.is_absolute())
        {
            return normalizedFilePath(path);
        }

        if (auto found = findOnPath(path))
        {
            return *found;
        }
        if (searchWatcom)
        {
            if (auto found = findWatcomLinker())
            {
                return *found;
            }
        }

        throw std::runtime_error("could not find tool '" + path.string() +
                                 "' on PATH.");
    }

    const std::filesystem::path name(defaultName);
    if (auto found = findOnPath(name))
    {
        return *found;
    }
    if (searchWatcom)
    {
        if (auto found = findWatcomLinker())
        {
            return *found;
        }
    }

    throw std::runtime_error(
        std::string("could not find ") + defaultName +
        "; pass the executable path or set " + environmentVariable + ".");
}

void setWatcomRootForLinker(const std::filesystem::path& linker)
{
    const std::filesystem::path binaryDirectory = linker.parent_path();
    if (environmentValue("WATCOM").empty())
    {
        std::string directoryName = binaryDirectory.filename().string();
        for (char& character : directoryName)
        {
            character = static_cast<char>(
                std::tolower(static_cast<unsigned char>(character)));
        }

        if (directoryName != "binnt" && directoryName != "binw")
        {
            throw std::runtime_error(
                "WATCOM is not set; set it to the Open Watcom installation "
                "directory or use a linker path under its binnt or binw "
                "folder.");
        }

        const std::filesystem::path root = binaryDirectory.parent_path();
        if (!std::filesystem::is_directory(root / "lib286"))
        {
            throw std::runtime_error(
                "could not determine the Open Watcom installation directory "
                "from linker path '" + linker.string() + "'.");
        }

#ifdef _WIN32
        const int watcomResult = _putenv_s("WATCOM", root.string().c_str());
#else
        const int watcomResult = setenv("WATCOM", root.string().c_str(), 1);
#endif
        if (watcomResult != 0)
        {
            throw std::runtime_error(
                "failed to set WATCOM for the linker process.");
        }
    }

#ifdef _WIN32
    const char pathSeparator = ';';
#else
    const char pathSeparator = ':';
#endif
    const std::string currentPath = environmentValue("PATH");
    const std::string linkerDirectory = binaryDirectory.string();
    const std::string newPath = currentPath.empty()
        ? linkerDirectory
        : linkerDirectory + pathSeparator + currentPath;
#ifdef _WIN32
    const int pathResult = _putenv_s("PATH", newPath.c_str());
#else
    const int pathResult = setenv("PATH", newPath.c_str(), 1);
#endif
    if (pathResult != 0)
    {
        throw std::runtime_error(
            "failed to add the Open Watcom linker directory to PATH.");
    }
}

#ifdef _WIN32
std::string quoteWindowsArgument(const std::string& argument)
{
    if (argument.find_first_of(" \t\n\v\"") == std::string::npos)
    {
        return argument;
    }

    std::string quoted = "\"";
    std::size_t backslashes = 0;
    for (char character : argument)
    {
        if (character == '\\')
        {
            ++backslashes;
        }
        else if (character == '"')
        {
            quoted.append(backslashes * 2 + 1, '\\');
            quoted.push_back('"');
            backslashes = 0;
        }
        else
        {
            quoted.append(backslashes, '\\');
            quoted.push_back(character);
            backslashes = 0;
        }
    }

    quoted.append(backslashes * 2, '\\');
    quoted.push_back('"');
    return quoted;
}
#endif

int runProcess(const std::filesystem::path& executable,
               const std::vector<std::string>& arguments)
{
    const std::string executableString = executable.string();
#ifdef _WIN32
    std::vector<std::string> quotedArguments;
    quotedArguments.reserve(arguments.size() + 1);
    quotedArguments.push_back(quoteWindowsArgument(executableString));
    for (const std::string& argument : arguments)
    {
        quotedArguments.push_back(quoteWindowsArgument(argument));
    }

    std::vector<const char*> argumentVector;
    argumentVector.reserve(quotedArguments.size() + 1);
    for (const std::string& argument : quotedArguments)
    {
        argumentVector.push_back(argument.c_str());
    }
    argumentVector.push_back(nullptr);

    const intptr_t result = _spawnv(
        _P_WAIT, executableString.c_str(), argumentVector.data());
    if (result == -1)
    {
        throw std::runtime_error(
            "failed to start '" + executableString + "': " +
            std::error_code(errno, std::generic_category()).message() + ".");
    }
    if (result > std::numeric_limits<int>::max())
    {
        throw std::runtime_error(
            "tool returned an invalid exit code: '" + executableString + "'.");
    }
    return static_cast<int>(result);
#else
    std::vector<std::string> argumentStorage;
    argumentStorage.reserve(arguments.size() + 1);
    argumentStorage.push_back(executableString);
    argumentStorage.insert(
        argumentStorage.end(), arguments.begin(), arguments.end());

    std::vector<char*> argumentVector;
    argumentVector.reserve(argumentStorage.size() + 1);
    for (std::string& argument : argumentStorage)
    {
        argumentVector.push_back(argument.data());
    }
    argumentVector.push_back(nullptr);

    const pid_t process = fork();
    if (process == -1)
    {
        throw std::runtime_error("failed to start '" + executableString +
                                 "': " +
                                 std::error_code(errno,
                                                 std::generic_category())
                                     .message() +
                                 ".");
    }
    if (process == 0)
    {
        execv(executableString.c_str(), argumentVector.data());
        _exit(127);
    }

    int status = 0;
    while (waitpid(process, &status, 0) == -1)
    {
        if (errno != EINTR)
        {
            throw std::runtime_error(
                "failed while waiting for '" + executableString + "': " +
                std::error_code(errno, std::generic_category()).message() +
                ".");
        }
    }
    if (WIFEXITED(status))
    {
        return WEXITSTATUS(status);
    }
    return 128;
#endif
}

void removeOutputIfPresent(const std::filesystem::path& path)
{
    std::error_code error;
    std::filesystem::remove(path, error);
    if (error)
    {
        throw std::runtime_error("cannot remove previous output '" +
                                 path.string() + "': " + error.message() +
                                 ".");
    }
}

std::filesystem::path makeTemporaryDirectory()
{
    const std::filesystem::path base = std::filesystem::temp_directory_path();
    const auto timestamp =
        std::chrono::steady_clock::now().time_since_epoch().count();
    for (std::size_t attempt = 0; attempt < 100; ++attempt)
    {
        const std::filesystem::path path =
            base / ("citu-link-" + std::to_string(timestamp) + "-" +
                    std::to_string(attempt));
        std::error_code error;
        if (std::filesystem::create_directory(path, error))
        {
            return path;
        }
        if (error && error != std::errc::file_exists)
        {
            throw std::runtime_error(
                "cannot create temporary linker directory '" +
                path.string() + "': " + error.message() + ".");
        }
    }

    throw std::runtime_error("cannot create a unique temporary linker "
                             "directory.");
}

class TemporaryDirectory
{
public:
    explicit TemporaryDirectory(std::filesystem::path path)
        : path_(std::move(path))
    {
    }

    ~TemporaryDirectory()
    {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }

    const std::filesystem::path& path() const
    {
        return path_;
    }

private:
    std::filesystem::path path_;
};

class WorkingDirectory
{
public:
    explicit WorkingDirectory(const std::filesystem::path& path)
        : previous_(std::filesystem::current_path())
    {
        std::filesystem::current_path(path);
    }

    ~WorkingDirectory()
    {
        if (!restored_)
        {
            std::error_code error;
            std::filesystem::current_path(previous_, error);
        }
    }

    void restore()
    {
        std::filesystem::current_path(previous_);
        restored_ = true;
    }

private:
    std::filesystem::path previous_;
    bool restored_ = false;
};

std::uint16_t readWord(const std::array<unsigned char, 28>& header,
                       std::size_t offset)
{
    return static_cast<std::uint16_t>(
        static_cast<std::uint16_t>(header[offset]) |
        (static_cast<std::uint16_t>(header[offset + 1]) << 8));
}

void verifyMzExecutable(const std::filesystem::path& path)
{
    std::ifstream input(path, std::ios::binary);
    if (!input)
    {
        throw std::runtime_error("linker did not create '" + path.string() +
                                 "'.");
    }

    std::array<unsigned char, 28> header{};
    input.read(reinterpret_cast<char*>(header.data()),
               static_cast<std::streamsize>(header.size()));
    if (input.gcount() != static_cast<std::streamsize>(header.size()) ||
        header[0] != 'M' || header[1] != 'Z')
    {
        throw std::runtime_error("linker output is not a valid DOS MZ "
                                 "executable: '" + path.string() + "'.");
    }

    const std::uint16_t bytesInLastPage = readWord(header, 2);
    const std::uint16_t pages = readWord(header, 4);
    const std::uint16_t headerParagraphs = readWord(header, 8);
    if (pages == 0 || bytesInLastPage > 511)
    {
        throw std::runtime_error("invalid DOS MZ header in '" +
                                 path.string() + "'.");
    }

    const std::uint64_t declaredSize =
        static_cast<std::uint64_t>(pages - 1) * 512 +
        (bytesInLastPage == 0 ? 512 : bytesInLastPage);
    const std::uint64_t headerSize =
        static_cast<std::uint64_t>(headerParagraphs) * 16;
    std::error_code error;
    const std::uint64_t actualSize = std::filesystem::file_size(path, error);
    if (error)
    {
        throw std::runtime_error("cannot inspect linker output '" +
                                 path.string() + "': " + error.message() +
                                 ".");
    }
    if (headerSize < header.size() || headerSize >= actualSize ||
        declaredSize != actualSize)
    {
        throw std::runtime_error("incomplete or inconsistent DOS MZ "
                                 "executable: '" + path.string() + "'.");
    }
}

}

DosToolchain resolveDosToolchain(
    const std::optional<std::filesystem::path>& assembler,
    const std::optional<std::filesystem::path>& linker)
{
    return {
        resolveTool(assembler, "CITU_MASM", "ml.exe", false),
        resolveTool(linker, "CITU_WLINK", "wlink.exe", true)
    };
}

void buildDosExecutable(const std::filesystem::path& assemblyPath,
                        const std::filesystem::path& objectPath,
                        const std::filesystem::path& executablePath,
                        const DosToolchain& toolchain)
{
    removeOutputIfPresent(objectPath);

    const int assemblerStatus = runProcess(
        toolchain.assembler,
        {"/nologo", "/c", "/omf",
         "/Fo" + objectPath.string(), assemblyPath.string()});
    if (assemblerStatus != 0)
    {
        throw std::runtime_error(
            "MASM assembler exited with code " +
            std::to_string(assemblerStatus) + ".");
    }
    if (!isFile(objectPath))
    {
        throw std::runtime_error("MASM assembler did not create '" +
                                 objectPath.string() + "'.");
    }

    setWatcomRootForLinker(toolchain.linker);
    TemporaryDirectory temporaryDirectory(makeTemporaryDirectory());
    const std::filesystem::path temporaryObject =
        temporaryDirectory.path() / "program.obj";
    const std::filesystem::path temporaryResponse =
        temporaryDirectory.path() / "link.rsp";
    const std::filesystem::path temporaryExecutable =
        temporaryDirectory.path() / "program.exe";
    std::error_code copyError;
    std::filesystem::copy_file(
        objectPath, temporaryObject,
        std::filesystem::copy_options::overwrite_existing, copyError);
    if (copyError)
    {
        throw std::runtime_error("cannot stage object file for WLINK: " +
                                 copyError.message() + ".");
    }

    {
        std::ofstream response(temporaryResponse, std::ios::binary);
        if (!response)
        {
            throw std::runtime_error("cannot create WLINK response file.");
        }
        response << "system dos\n"
                 << "name program.exe\n"
                 << "file program.obj\n";
        response.flush();
        if (!response)
        {
            throw std::runtime_error("failed while writing WLINK response "
                                     "file.");
        }
    }

    int linkerStatus = 0;
    {
        WorkingDirectory workingDirectory(temporaryDirectory.path());
        linkerStatus = runProcess(toolchain.linker, {"@link.rsp"});
        workingDirectory.restore();
    }
    if (linkerStatus != 0)
    {
        throw std::runtime_error(
            "Open Watcom linker exited with code " +
            std::to_string(linkerStatus) + ".");
    }

    verifyMzExecutable(temporaryExecutable);
    std::filesystem::copy_file(
        temporaryExecutable, executablePath,
        std::filesystem::copy_options::overwrite_existing, copyError);
    if (copyError)
    {
        throw std::runtime_error("cannot write executable '" +
                                 executablePath.string() + "': " +
                                 copyError.message() + ".");
    }
    verifyMzExecutable(executablePath);
}

}
}
