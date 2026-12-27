#ifndef NICO_CORE_FILE_SYSTEM_H
#define NICO_CORE_FILE_SYSTEM_H

#include <cerrno>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>
#include <unordered_map>
#include <utility>

/**
 * @brief An interface for interacting with the file system.
 *
 */
class IFileSystem {
public:
    virtual ~IFileSystem() = default;

    /**
     * @brief Checks if a file exists at the given path.
     *
     * @param path The path to the file to check.
     * @return bool True if the file exists, false otherwise.
     */
    virtual bool exists(const std::filesystem::path& path) const = 0;

    /**
     * @brief Reads the content of a file at the given path into a string.
     *
     * @param path The path to the file to read.
     * @return std::pair<std::string, std::error_code> A pair containing the
     * file content and an error code. The error code is empty on success.
     */
    virtual std::pair<std::string, std::error_code>
    read_file(const std::filesystem::path& path) const = 0;
};

class RealFileSystem : public IFileSystem {
public:
    bool exists(const std::filesystem::path& path) const override {
        return std::filesystem::exists(path);
    }

    std::pair<std::string, std::error_code>
    read_file(const std::filesystem::path& path) const override {
        std::error_code error;
        const auto file_status = std::filesystem::status(path, error);
        if (error) {
            return {"", error};
        }
        if (file_status.type() == std::filesystem::file_type::not_found) {
            return {
                "",
                std::make_error_code(std::errc::no_such_file_or_directory)
            };
        }
        if (std::filesystem::is_directory(file_status)) {
            return {"", std::make_error_code(std::errc::is_a_directory)};
        }

        errno = 0;
        std::ifstream file(path, std::ios::binary);
        if (!file) {
            return {
                "",
                errno != 0
                    ? std::error_code(errno, std::generic_category())
                    : std::make_error_code(std::errc::io_error)
            };
        }

        std::string content(
            (std::istreambuf_iterator<char>(file)),
            std::istreambuf_iterator<char>()
        );
        if (file.bad()) {
            return {"", std::make_error_code(std::errc::io_error)};
        }
        return {std::move(content), {}};
    }
};

/**
 * @brief An in-memory implementation of the IFileSystem interface.
 *
 * This class allows for the simulation of file system operations without
 * accessing the actual file system.
 * This makes it ideal for testing features of the compiler that operate on
 * files, without the need to create actual files on disk.
 *
 */
class InMemoryFileSystem : public IFileSystem {
    // A map to store file paths and their corresponding content.
    std::unordered_map<std::string, std::string> files;

    /**
     * @brief Normalizes a file path, removing rendant elements like "." and
     * "..".
     *
     * For example, the path "foo/./bar/../baz" would be normalized to
     * "foo/baz".
     *
     * @param path The path to normalize.
     * @return std::string The normalized path as a string.
     */
    static std::string normalize(const std::filesystem::path& path) {
        return path.lexically_normal().generic_string();
    }

public:
    InMemoryFileSystem() = default;

    bool exists(const std::filesystem::path& path) const override {
        return files.find(normalize(path)) != files.end();
    }

    std::pair<std::string, std::error_code>
    read_file(const std::filesystem::path& path) const override {
        auto it = files.find(normalize(path));
        if (it != files.end()) {
            return {it->second, {}};
        }
        else {
            return {
                "",
                std::make_error_code(std::errc::no_such_file_or_directory)
            };
        }
    }

    /**
     * @brief Adds a file to the in-memory file system with the given path and
     * content.
     *
     * @param path The path of the file to add.
     * @param content The content of the file to add.
     */
    void
    add_file(const std::filesystem::path& path, const std::string& content) {
        files[normalize(path)] = content;
    }
};

#endif // NICO_CORE_FILE_SYSTEM_H
