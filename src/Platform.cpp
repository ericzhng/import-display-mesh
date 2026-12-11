#include "Platform.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <system_error>
#include <vector>

#include <tinyfiledialogs.h>

#ifdef _WIN32
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace
{
    bool fileExists(const fs::path &path)
    {
        std::error_code ec;
        return fs::is_regular_file(path, ec);
    }

#ifndef _WIN32
    // Runs a shell command and returns the first line of its stdout (without
    // the trailing newline), or nothing if the command failed.
    std::optional<std::string> runCommand(const char *command)
    {
        FILE *pipe = popen(command, "r");
        if (!pipe)
        {
            return std::nullopt;
        }
        std::array<char, 512> buffer{};
        std::string output;
        if (fgets(buffer.data(), static_cast<int>(buffer.size()), pipe))
        {
            output = buffer.data();
        }
        const int status = pclose(pipe);
        if (status != 0 || output.empty())
        {
            return std::nullopt;
        }
        while (!output.empty() && (output.back() == '\n' || output.back() == '\r'))
        {
            output.pop_back();
        }
        return output;
    }
#endif
} // namespace

namespace platform
{
    fs::path executableDir()
    {
        static const fs::path dir = []
        {
#ifdef _WIN32
            std::vector<wchar_t> buffer(MAX_PATH);
            for (;;)
            {
                const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
                if (length == 0)
                {
                    return fs::current_path();
                }
                if (length < buffer.size())
                {
                    return fs::path(std::wstring(buffer.data(), length)).parent_path();
                }
                buffer.resize(buffer.size() * 2);
            }
#else
            std::error_code ec;
            const fs::path exe = fs::read_symlink("/proc/self/exe", ec);
            return ec ? fs::current_path() : exe.parent_path();
#endif
        }();
        return dir;
    }

    fs::path resourcePath(std::string_view relativePath)
    {
        const fs::path relative(relativePath);
        const fs::path besideExe = executableDir() / relative;
        std::error_code ec;
        if (fs::exists(besideExe, ec))
        {
            return besideExe;
        }
        return fs::current_path(ec) / relative;
    }

    std::optional<fs::path> findSystemUiFont()
    {
        if (const char *overridePath = std::getenv("MESHVIEWER_FONT"))
        {
            if (fileExists(overridePath))
            {
                return fs::path(overridePath);
            }
            std::cerr << "MESHVIEWER_FONT points to a missing file: " << overridePath << std::endl;
        }

#ifdef _WIN32
        std::array<wchar_t, MAX_PATH> windowsDir{};
        const UINT length = GetWindowsDirectoryW(windowsDir.data(), static_cast<UINT>(windowsDir.size()));
        const fs::path fontsDir = (length > 0 ? fs::path(windowsDir.data()) : fs::path(L"C:\\Windows")) / L"Fonts";
        for (const wchar_t *name : {L"segoeui.ttf", L"calibri.ttf", L"arial.ttf"})
        {
            if (fileExists(fontsDir / name))
            {
                return fontsDir / name;
            }
        }
#else
        // fontconfig knows the user's configured sans-serif font.
        if (auto matched = runCommand("fc-match -f '%{file}' sans-serif 2>/dev/null"))
        {
            const fs::path path(*matched);
            const auto ext = path.extension().string();
            if (fileExists(path) && (ext == ".ttf" || ext == ".otf" || ext == ".TTF" || ext == ".OTF"))
            {
                return path;
            }
        }
        for (const char *candidate : {
                 "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
                 "/usr/share/fonts/TTF/DejaVuSans.ttf",
                 "/usr/share/fonts/dejavu/DejaVuSans.ttf",
                 "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf",
                 "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
                 "/usr/share/fonts/liberation-sans/LiberationSans-Regular.ttf",
                 "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
                 "/usr/share/fonts/noto/NotoSans-Regular.ttf"})
        {
            if (fileExists(candidate))
            {
                return fs::path(candidate);
            }
        }
#endif
        return std::nullopt;
    }

    std::optional<bool> systemPrefersDarkTheme()
    {
#ifdef _WIN32
        DWORD value = 0;
        DWORD size = sizeof(value);
        const LSTATUS status = RegGetValueW(
            HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
            L"AppsUseLightTheme",
            RRF_RT_REG_DWORD,
            nullptr,
            &value,
            &size);
        if (status != ERROR_SUCCESS)
        {
            return std::nullopt;
        }
        return value == 0;
#else
        if (const char *gtkTheme = std::getenv("GTK_THEME"))
        {
            if (std::string_view(gtkTheme).find(":dark") != std::string_view::npos)
            {
                return true;
            }
        }
        // GNOME 42+ and most GTK-based desktops expose this key.
        if (auto scheme = runCommand("gsettings get org.gnome.desktop.interface color-scheme 2>/dev/null"))
        {
            if (scheme->find("prefer-dark") != std::string::npos)
            {
                return true;
            }
            if (scheme->find("prefer-light") != std::string::npos || scheme->find("default") != std::string::npos)
            {
                return false;
            }
        }
        return std::nullopt;
#endif
    }

    void showErrorMessage(const std::string &title, const std::string &message)
    {
        std::cerr << title << ": " << message << std::endl;
        // tinyfiledialogs rejects quotes in some backends; replace them.
        std::string safeMessage = message;
        for (char &c : safeMessage)
        {
            if (c == '"' || c == '\'')
            {
                c = '`';
            }
        }
        tinyfd_messageBox(title.c_str(), safeMessage.c_str(), "ok", "error", 1);
    }
} // namespace platform
