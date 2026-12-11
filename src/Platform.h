#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

// Small OS abstraction for Windows and Linux.
namespace platform
{
    // Directory that contains the running executable.
    std::filesystem::path executableDir();

    // Resolves a resource such as "shaders/shader.vs". Looks next to the
    // executable first, then in the current working directory.
    std::filesystem::path resourcePath(std::string_view relativePath);

    // Finds a sans-serif TrueType font for the on-screen labels.
    // The MESHVIEWER_FONT environment variable overrides the search.
    std::optional<std::filesystem::path> findSystemUiFont();

    // True if the OS prefers a dark theme, false if light, empty if unknown.
    std::optional<bool> systemPrefersDarkTheme();

    // Logs the message to stderr and shows a native error dialog, which
    // matters in Release builds on Windows where there is no console.
    void showErrorMessage(const std::string &title, const std::string &message);
}
