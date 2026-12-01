#pragma once

// Best times stored locally per level code, one "CODE<TAB>MILLISECONDS<TAB>YYYY-MM-DD" line each.

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cmath>
#include <cstdint>
#include <cwchar>
#include <map>
#include <string>

namespace truck_game {

struct BestTime {
    std::uint32_t ms = 0;
    std::wstring date;
};

using BestTimes = std::map<std::wstring, BestTime>;

struct ScoreLoad {
    bool ok = true;
    bool missing = false;
    int bad_lines = 0;
    std::wstring error;
};

constexpr std::uint32_t max_score_ms = 100u * 3600u * 1000u;
constexpr DWORD max_score_file_bytes = 4u * 1024u * 1024u;

inline std::uint32_t to_ms(float seconds) {
    if (!(seconds > 0.0f)) return 0;
    const double ms = std::round(static_cast<double>(seconds) * 1000.0);
    return ms >= max_score_ms ? max_score_ms : static_cast<std::uint32_t>(ms);
}

inline bool valid_score_code(const std::wstring& code) {
    if (code.empty() || code.size() > 16) return false;
    for (const wchar_t c : code) {
        const bool ok = (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9') || c == L'-';
        if (!ok) return false;
    }
    return true;
}

inline bool valid_score_date(const std::string& date) {
    if (date.empty()) return true;
    if (date.size() != 10 || date[4] != '-' || date[7] != '-') return false;
    for (std::size_t i = 0; i < date.size(); ++i) {
        if (i != 4 && i != 7 && (date[i] < '0' || date[i] > '9')) return false;
    }
    return true;
}

// Keeps the faster time for a code. Returns true when the time is new or strictly better.
inline bool improve_best(BestTimes& times, const std::wstring& code, std::uint32_t ms, const std::wstring& date) {
    auto found = times.find(code);
    if (found != times.end() && found->second.ms <= ms) return false;
    times[code] = BestTime{ms, date};
    return true;
}

// Adds every valid line of a best-times file; returns the number of unreadable lines.
inline int parse_best_times(const std::string& text, BestTimes& out) {
    int bad = 0;
    std::size_t start = 0;
    while (start < text.size()) {
        std::size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(start, end - start);
        start = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF &&
            static_cast<unsigned char>(line[1]) == 0xBB && static_cast<unsigned char>(line[2]) == 0xBF) {
            line.erase(0, 3);
        }
        if (line.empty() || line[0] == '#') continue;
        const std::size_t tab1 = line.find('\t');
        const std::size_t tab2 = tab1 == std::string::npos ? std::string::npos : line.find('\t', tab1 + 1);
        const std::string code = line.substr(0, tab1);
        const std::string digits = tab1 == std::string::npos ? std::string()
            : line.substr(tab1 + 1, tab2 == std::string::npos ? std::string::npos : tab2 - tab1 - 1);
        const std::string date = tab2 == std::string::npos ? std::string() : line.substr(tab2 + 1);
        std::wstring wide_code(code.begin(), code.end());
        bool ok = valid_score_code(wide_code) && !digits.empty() && digits.size() <= 9 && valid_score_date(date);
        std::uint32_t ms = 0;
        for (const char c : digits) {
            if (c < '0' || c > '9') {
                ok = false;
                break;
            }
            ms = ms * 10u + static_cast<std::uint32_t>(c - '0');
        }
        if (!ok || ms == 0 || ms > max_score_ms) {
            ++bad;
            continue;
        }
        improve_best(out, wide_code, ms, std::wstring(date.begin(), date.end()));
    }
    return bad;
}

// Codes and dates are validated ASCII, so a per-character narrowing is exact.
inline std::string ascii(const std::wstring& text) {
    std::string out;
    out.reserve(text.size());
    for (const wchar_t c : text) out += c < 128 ? static_cast<char>(c) : '?';
    return out;
}

inline std::string format_best_times(const BestTimes& times) {
    std::string text = "# Truck Yard best times v1: level code, milliseconds, date\r\n";
    for (const auto& entry : times) {
        if (!valid_score_code(entry.first) || entry.second.ms == 0) continue;
        text += ascii(entry.first);
        text += '\t';
        text += std::to_string(entry.second.ms);
        const std::string date = ascii(entry.second.date);
        if (valid_score_date(date) && !date.empty()) {
            text += '\t';
            text += date;
        }
        text += "\r\n";
    }
    return text;
}

inline std::wstring windows_error(DWORD code) {
    wchar_t* buffer = nullptr;
    const DWORD length = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, code,
        0, reinterpret_cast<wchar_t*>(&buffer), 0, nullptr);
    std::wstring text = length && buffer ? std::wstring(buffer, length) : L"Windows error " + std::to_wstring(code);
    if (buffer) LocalFree(buffer);
    while (!text.empty() && (text.back() == L'\n' || text.back() == L'\r' || text.back() == L' ' ||
                             text.back() == L'.')) {
        text.pop_back();
    }
    return text;
}

inline std::wstring today_date() {
    SYSTEMTIME now{};
    GetLocalTime(&now);
    wchar_t text[16];
    std::swprintf(text, 16, L"%04u-%02u-%02u", now.wYear, now.wMonth, now.wDay);
    return text;
}

// %LOCALAPPDATA%\TruckYard\best-times.txt, or empty with an error message.
inline std::wstring default_best_times_path(std::wstring& error) {
    wchar_t base[MAX_PATH];
    const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) {
        error = L"The LOCALAPPDATA folder isn't available";
        return {};
    }
    return std::wstring(base, length) + L"\\TruckYard\\best-times.txt";
}

inline ScoreLoad load_best_times(const std::wstring& path, BestTimes& out) {
    ScoreLoad result;
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        const DWORD code = GetLastError();
        if (code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND) {
            result.missing = true;
        } else {
            result.ok = false;
            result.error = L"Couldn't read the best-times file: " + windows_error(code);
        }
        return result;
    }
    LARGE_INTEGER size{};
    std::string text;
    if (!GetFileSizeEx(file, &size)) {
        result.ok = false;
        result.error = L"Couldn't read the best-times file: " + windows_error(GetLastError());
    } else if (size.QuadPart > max_score_file_bytes) {
        result.ok = false;
        result.error = L"Couldn't read the best-times file: it is unexpectedly large";
    } else {
        text.resize(static_cast<std::size_t>(size.QuadPart));
        DWORD read = 0;
        if (!text.empty() && (!ReadFile(file, &text[0], static_cast<DWORD>(text.size()), &read, nullptr) ||
                              read != text.size())) {
            result.ok = false;
            result.error = L"Couldn't read the best-times file: " + windows_error(GetLastError());
        }
    }
    CloseHandle(file);
    if (result.ok) result.bad_lines = parse_best_times(text, out);
    return result;
}

// Records the time in memory, then merges with the file on disk (another game window may have
// saved meanwhile) and replaces the file atomically. On failure, memory still has the time.
inline bool save_best_times(const std::wstring& path, BestTimes& memory, std::wstring& error) {
    if (path.empty()) {
        if (error.empty()) error = L"No save location is available";
        return false;
    }
    BestTimes disk;
    const ScoreLoad existing = load_best_times(path, disk);
    if (!existing.ok) {
        error = existing.error;
        return false;
    }
    if (existing.bad_lines > 0) {
        const std::wstring backup = path + L".bak";
        if (!CopyFileW(path.c_str(), backup.c_str(), FALSE)) {
            error = L"Couldn't make a .bak copy of the damaged file: " + windows_error(GetLastError());
            return false;
        }
    }
    for (const auto& entry : disk) improve_best(memory, entry.first, entry.second.ms, entry.second.date);

    const std::size_t slash = path.find_last_of(L"\\/");
    if (slash != std::wstring::npos && slash > 0) {
        const std::wstring folder = path.substr(0, slash);
        if (!CreateDirectoryW(folder.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) {
            error = L"Couldn't create the save folder: " + windows_error(GetLastError());
            return false;
        }
    }
    const std::string text = format_best_times(memory);
    const std::wstring temp = path + L".tmp";
    HANDLE file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        error = L"Couldn't write the best-times file: " + windows_error(GetLastError());
        return false;
    }
    DWORD written = 0;
    const bool wrote = WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) &&
                       written == text.size() && FlushFileBuffers(file);
    const DWORD write_error = GetLastError();
    CloseHandle(file);
    if (!wrote) {
        DeleteFileW(temp.c_str());
        error = L"Couldn't write the best-times file: " + windows_error(write_error);
        return false;
    }
    if (!MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        const DWORD move_error = GetLastError();
        DeleteFileW(temp.c_str());
        error = L"Couldn't replace the best-times file: " + windows_error(move_error);
        return false;
    }
    error.clear();
    return true;
}

} // namespace truck_game
