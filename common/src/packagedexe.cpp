#include "packagedexe.h"

#include <algorithm>
#include <array>
#include <codecvt>
#include <cstring>
#include <fstream>
#include <limits>
#include <locale>
#include <numeric>
#include <system_error>

namespace {
    using JarCommon::ByteArray;

    std::expected<std::string, std::wstring> toUtf8(const std::wstring &value) {
        try {
            return std::wstring_convert<std::codecvt_utf8<wchar_t>>().to_bytes(value);
        } catch (const std::range_error &) {
            return std::unexpected(L"参数包含无法编码为 UTF-8 的字符");
        }
    }

    std::expected<std::wstring, std::wstring> fromUtf8(const std::string &value) {
        try {
            return std::wstring_convert<std::codecvt_utf8<wchar_t>>().from_bytes(value);
        } catch (const std::range_error &) {
            return std::unexpected(L"EXE 参数不是有效的 UTF-8 文本");
        }
    }

    std::wstring joinArguments(const std::vector<std::wstring> &arguments) {
        std::wstring result;
        for (std::size_t index = 0; index < arguments.size(); ++index) {
            if (index > 0) {
                result.push_back(L'\n');
            }
            result.append(arguments[index]);
        }
        return result;
    }

    std::vector<std::wstring> splitArguments(const std::wstring &value) {
        std::vector<std::wstring> result;
        std::size_t begin = 0;
        while (begin <= value.size()) {
            const std::size_t end = value.find(L'\n', begin);
            const std::wstring argument = value.substr(begin, end - begin);
            if (!argument.empty()) {
                result.push_back(argument);
            }
            if (end == std::wstring::npos) {
                break;
            }
            begin = end + 1;
        }
        return result;
    }

    bool checkedAdd(const std::uint64_t left, const std::uint64_t right, std::uint64_t &result) {
        if (right > std::numeric_limits<std::uint64_t>::max() - left) {
            return false;
        }
        result = left + right;
        return true;
    }

    std::expected<std::uint64_t, std::wstring> stringBytesSize(const JarCommon::JarFooter &footer) {
        const std::array<std::uint32_t, 7> lengths{
            footer.mainClassLength,
            footer.jvmArgsLength,
            footer.programArgsLength,
            footer.javaPathLength,
            footer.jarExtractPathLength,
            footer.splashProgramNameLength,
            footer.splashProgramVersionLength,
        };
        std::uint64_t total = 0;
        for (const std::uint32_t length : lengths) {
            if (!checkedAdd(total, length, total)) {
                return std::unexpected(L"EXE 参数长度溢出");
            }
        }
        return total;
    }

    std::expected<std::string, std::wstring> readString(std::ifstream &file, const std::uint32_t length) {
        std::string result(length, '\0');
        if (length == 0) {
            return result;
        }
        file.read(result.data(), static_cast<std::streamsize>(length));
        if (file.gcount() != static_cast<std::streamsize>(length)) {
            return std::unexpected(L"读取 EXE 参数失败");
        }
        return result;
    }

    std::expected<void, std::wstring> appendBytes(ByteArray &target, const std::string &value) {
        if (value.size() > std::numeric_limits<std::uint32_t>::max()) {
            return std::unexpected(L"单个 EXE 参数超过 4 GiB");
        }
        const auto *begin = reinterpret_cast<const std::byte *>(value.data());
        target.insert(target.end(), begin, begin + value.size());
        return {};
    }

    std::expected<void, std::wstring> copyPrefix(std::ifstream &source, std::ofstream &output,
                                                 std::uint64_t bytesToCopy) {
        std::array<char, 64 * 1024> buffer{};
        while (bytesToCopy > 0) {
            const std::size_t chunkSize = static_cast<std::size_t>(std::min<std::uint64_t>(bytesToCopy, buffer.size()));
            source.read(buffer.data(), static_cast<std::streamsize>(chunkSize));
            if (source.gcount() != static_cast<std::streamsize>(chunkSize)) {
                return std::unexpected(L"读取 EXE 不可变数据失败");
            }
            output.write(buffer.data(), static_cast<std::streamsize>(chunkSize));
            if (!output) {
                return std::unexpected(L"写入 EXE 不可变数据失败");
            }
            bytesToCopy -= chunkSize;
        }
        return {};
    }
} // namespace

namespace JarCommon {
    std::expected<PackagedExeInfo, std::wstring> readPackagedExe(const std::filesystem::path &path) {
        std::error_code error;
        const std::uint64_t fileSize = std::filesystem::file_size(path, error);
        if (error) {
            return std::unexpected(L"无法获取 EXE 文件大小");
        }
        if (fileSize < sizeof(JarFooter)) {
            return std::unexpected(L"文件太小，不包含有效的 JARF 尾部");
        }

        std::ifstream file(path, std::ios::binary);
        if (!file) {
            return std::unexpected(L"无法打开 EXE 文件");
        }
        file.seekg(static_cast<std::streamoff>(fileSize - sizeof(JarFooter)));
        JarFooter footer{};
        file.read(reinterpret_cast<char *>(&footer), sizeof(footer));
        if (file.gcount() != sizeof(footer)) {
            return std::unexpected(L"读取 JARF 尾部失败");
        }
        if (footer.magic != JAR_MAGIC) {
            return std::unexpected(L"文件不是当前版本生成的 JARF EXE");
        }
        if (footer.launchMode != LaunchMode::JavaExe && footer.launchMode != LaunchMode::DirectJVM) {
            return std::unexpected(L"EXE 包含无效的启动模式");
        }

        const auto stringsSizeResult = stringBytesSize(footer);
        if (!stringsSizeResult) {
            return std::unexpected(stringsSizeResult.error());
        }
        const std::uint64_t stringsSize = stringsSizeResult.value();
        if (stringsSize > fileSize - sizeof(JarFooter)) {
            return std::unexpected(L"EXE 参数长度超出文件范围");
        }
        const std::uint64_t stringsOffset = fileSize - sizeof(JarFooter) - stringsSize;

        std::uint64_t immutableEnd = footer.jarOffset;
        if (!checkedAdd(immutableEnd, footer.jarSize, immutableEnd) ||
            !checkedAdd(immutableEnd, footer.splashImageSize, immutableEnd) || immutableEnd != stringsOffset) {
            return std::unexpected(L"EXE 的 JAR、图片或参数偏移无效");
        }

        file.seekg(static_cast<std::streamoff>(stringsOffset));
        const auto mainClass = readString(file, footer.mainClassLength);
        const auto jvmArgs = readString(file, footer.jvmArgsLength);
        const auto programArgs = readString(file, footer.programArgsLength);
        const auto javaPath = readString(file, footer.javaPathLength);
        const auto jarExtractPath = readString(file, footer.jarExtractPathLength);
        const auto splashProgramName = readString(file, footer.splashProgramNameLength);
        const auto splashProgramVersion = readString(file, footer.splashProgramVersionLength);
        if (!mainClass || !jvmArgs || !programArgs || !javaPath || !jarExtractPath || !splashProgramName ||
            !splashProgramVersion) {
            return std::unexpected(L"读取 EXE 参数失败");
        }

        const auto mainClassWide = fromUtf8(mainClass.value());
        const auto jvmArgsWide = fromUtf8(jvmArgs.value());
        const auto programArgsWide = fromUtf8(programArgs.value());
        const auto javaPathWide = fromUtf8(javaPath.value());
        const auto jarExtractPathWide = fromUtf8(jarExtractPath.value());
        const auto splashProgramNameWide = fromUtf8(splashProgramName.value());
        const auto splashProgramVersionWide = fromUtf8(splashProgramVersion.value());
        if (!mainClassWide || !jvmArgsWide || !programArgsWide || !javaPathWide || !jarExtractPathWide ||
            !splashProgramNameWide || !splashProgramVersionWide) {
            return std::unexpected(L"EXE 包含无效的 UTF-8 参数");
        }

        return PackagedExeInfo{
            .layout =
                {
                    .jarOffset = footer.jarOffset,
                    .jarSize = footer.jarSize,
                    .splashImageSize = footer.splashImageSize,
                    .timestamp = footer.timestamp,
                },
            .parameters =
                {
                    .splashShowProgress = footer.splashShowProgress,
                    .splashShowProgressText = footer.splashShowProgressText,
                    .launchTime = footer.launchTime,
                    .javaVersion = footer.javaVersion,
                    .mainClass = mainClassWide.value(),
                    .jvmArgs = splitArguments(jvmArgsWide.value()),
                    .programArgs = splitArguments(programArgsWide.value()),
                    .javaPath = javaPathWide.value(),
                    .jarExtractPath = jarExtractPathWide.value(),
                    .splashProgramName = splashProgramNameWide.value(),
                    .splashProgramVersion = splashProgramVersionWide.value(),
                    .launchMode = footer.launchMode,
                    .titlePosX = footer.titlePosX,
                    .titlePosY = footer.titlePosY,
                    .versionPosX = footer.versionPosX,
                    .versionPosY = footer.versionPosY,
                    .statusPosX = footer.statusPosX,
                    .statusPosY = footer.statusPosY,
                    .titleFontSizePercent = footer.titleFontSizePercent,
                    .versionFontSizePercent = footer.versionFontSizePercent,
                    .statusFontSizePercent = footer.statusFontSizePercent,
                },
        };
    }

    std::expected<ByteArray, std::wstring> encodePackagedExeTrailer(const PackagedExeLayout &layout,
                                                                    const PackagedExeParameters &parameters) {
        const std::array<std::wstring, 7> wideStrings{
            parameters.mainClass,
            joinArguments(parameters.jvmArgs),
            joinArguments(parameters.programArgs),
            parameters.javaPath,
            parameters.jarExtractPath,
            parameters.splashProgramName,
            parameters.splashProgramVersion,
        };
        std::array<std::string, 7> strings;
        for (std::size_t index = 0; index < wideStrings.size(); ++index) {
            const auto encoded = toUtf8(wideStrings[index]);
            if (!encoded) {
                return std::unexpected(encoded.error());
            }
            strings[index] = encoded.value();
            if (strings[index].size() > std::numeric_limits<std::uint32_t>::max()) {
                return std::unexpected(L"单个 EXE 参数超过 4 GiB");
            }
        }

        const JarFooter footer{
            .magic = JAR_MAGIC,
            .jarOffset = layout.jarOffset,
            .jarSize = layout.jarSize,
            .splashImageSize = layout.splashImageSize,
            .splashShowProgress = parameters.splashShowProgress,
            .splashShowProgressText = parameters.splashShowProgressText,
            .launchTime = parameters.launchTime,
            .timestamp = layout.timestamp,
            .javaVersion = parameters.javaVersion,
            .mainClassLength = static_cast<std::uint32_t>(strings[0].size()),
            .jvmArgsLength = static_cast<std::uint32_t>(strings[1].size()),
            .programArgsLength = static_cast<std::uint32_t>(strings[2].size()),
            .javaPathLength = static_cast<std::uint32_t>(strings[3].size()),
            .jarExtractPathLength = static_cast<std::uint32_t>(strings[4].size()),
            .splashProgramNameLength = static_cast<std::uint32_t>(strings[5].size()),
            .splashProgramVersionLength = static_cast<std::uint32_t>(strings[6].size()),
            .launchMode = parameters.launchMode,
            .titlePosX = parameters.titlePosX,
            .titlePosY = parameters.titlePosY,
            .versionPosX = parameters.versionPosX,
            .versionPosY = parameters.versionPosY,
            .statusPosX = parameters.statusPosX,
            .statusPosY = parameters.statusPosY,
            .titleFontSizePercent = parameters.titleFontSizePercent,
            .versionFontSizePercent = parameters.versionFontSizePercent,
            .statusFontSizePercent = parameters.statusFontSizePercent,
        };

        ByteArray trailer;
        const std::size_t textSize =
            std::accumulate(strings.begin(), strings.end(), std::size_t{0},
                            [](const std::size_t total, const std::string &value) { return total + value.size(); });
        trailer.reserve(textSize + sizeof(footer));
        for (const std::string &value : strings) {
            if (const auto appended = appendBytes(trailer, value); !appended) {
                return std::unexpected(appended.error());
            }
        }
        const auto *footerBegin = reinterpret_cast<const std::byte *>(&footer);
        trailer.insert(trailer.end(), footerBegin, footerBegin + sizeof(footer));
        return trailer;
    }

    std::expected<void, std::wstring> rewritePackagedExeParameters(const std::filesystem::path &sourcePath,
                                                                   const std::filesystem::path &outputPath,
                                                                   const PackagedExeParameters &parameters) {
        std::error_code error;
        if (std::filesystem::equivalent(sourcePath, outputPath, error) && !error) {
            return std::unexpected(L"源文件和输出文件不能相同，请使用临时文件完成原子替换");
        }

        const auto info = readPackagedExe(sourcePath);
        if (!info) {
            return std::unexpected(info.error());
        }
        const auto trailer = encodePackagedExeTrailer(info->layout, parameters);
        if (!trailer) {
            return std::unexpected(trailer.error());
        }

        std::ifstream source(sourcePath, std::ios::binary);
        std::ofstream output(outputPath, std::ios::binary | std::ios::trunc);
        if (!source) {
            return std::unexpected(L"无法打开源 EXE");
        }
        if (!output) {
            return std::unexpected(L"无法创建输出 EXE");
        }

        const std::uint64_t immutableSize =
            info->layout.jarOffset + info->layout.jarSize + info->layout.splashImageSize;
        if (const auto copied = copyPrefix(source, output, immutableSize); !copied) {
            return std::unexpected(copied.error());
        }
        output.write(reinterpret_cast<const char *>(trailer->data()), static_cast<std::streamsize>(trailer->size()));
        if (!output) {
            return std::unexpected(L"写入 EXE 参数失败");
        }
        output.flush();
        if (!output) {
            return std::unexpected(L"刷新 EXE 参数到磁盘失败");
        }
        return {};
    }
} // namespace JarCommon
