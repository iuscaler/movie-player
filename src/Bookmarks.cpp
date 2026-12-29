#include "Bookmarks.h"

#include <windows.h>

#include <shlwapi.h>

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>

namespace {

constexpr double kSamePlaceSeconds = 1.0;
constexpr double kExactSeconds = 0.0005;
// Held while the file is read and written back, so two windows changing it at once
// don't lose each other's changes.
constexpr wchar_t kFileMutex[] = L"Local\\MoviePlayer.Bookmarks";

std::filesystem::path BookmarksPath() {
    wchar_t appData[MAX_PATH];
    const DWORD length = GetEnvironmentVariableW(L"APPDATA", appData, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) {
        return {};
    }
    return std::filesystem::path(appData) / L"MoviePlayer" / L"bookmarks.txt";
}

std::wstring FromUtf8(const std::string& text) {
    std::wstring wide(text.size(), L'\0');
    wide.resize(static_cast<size_t>(MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), static_cast<int>(wide.size()))));
    return wide;
}

std::string ToUtf8(const std::wstring& text) {
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string narrow(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), narrow.data(), size, nullptr, nullptr);
    return narrow;
}

bool SameFile(const std::wstring& a, const std::wstring& b) {
    return _wcsicmp(a.c_str(), b.c_str()) == 0;
}

void Sort(std::vector<Bookmark>& bookmarks) {
    std::stable_sort(bookmarks.begin(), bookmarks.end(), [](const Bookmark& a, const Bookmark& b) {
        const int files = StrCmpLogicalW(a.path.c_str(), b.path.c_str());
        return files != 0 ? files < 0 : a.position < b.position;
    });
}

// One per line: the position in seconds, a tab, then the path, in UTF-8.
std::vector<Bookmark> Read(const std::filesystem::path& path) {
    std::vector<Bookmark> bookmarks;
    std::ifstream in(path, std::ios::binary);
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        const size_t tab = line.find('\t');
        if (tab == std::string::npos || tab + 1 >= line.size()) {
            continue;
        }
        char* end = nullptr;
        const std::string number = line.substr(0, tab);
        const double position = std::strtod(number.c_str(), &end);
        if (end != number.c_str() + number.size() || !std::isfinite(position) || position < 0.0) {
            continue;
        }
        bookmarks.push_back({FromUtf8(line.substr(tab + 1)), position});
    }
    Sort(bookmarks);
    return bookmarks;
}

// Written to a new file that then takes the old one's place, so a crash midway can't
// leave half a list.
void Write(const std::filesystem::path& path, const std::vector<Bookmark>& bookmarks) {
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    std::filesystem::path temporary = path;
    temporary += L".new";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        for (const Bookmark& bookmark : bookmarks) {
            char position[32];
            snprintf(position, sizeof(position), "%.3f", bookmark.position);
            out << position << '\t' << ToUtf8(bookmark.path) << "\r\n";
        }
        if (!out) {
            return;
        }
    }
    MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}

// Reads the list, lets `change` edit it, and writes it back if it says it changed.
template <typename Change>
bool Update(Change change) {
    const std::filesystem::path path = BookmarksPath();
    if (path.empty()) {
        return false;
    }
    const HANDLE lock = CreateMutexW(nullptr, FALSE, kFileMutex);
    const bool locked = lock && WaitForSingleObject(lock, 2000) != WAIT_TIMEOUT;
    std::vector<Bookmark> bookmarks = Read(path);
    const bool changed = change(bookmarks);
    if (changed) {
        Sort(bookmarks);
        Write(path, bookmarks);
    }
    if (locked) {
        ReleaseMutex(lock);
    }
    if (lock) {
        CloseHandle(lock);
    }
    return changed;
}

}  // namespace

std::vector<Bookmark> LoadBookmarks() {
    const std::filesystem::path path = BookmarksPath();
    return path.empty() ? std::vector<Bookmark>{} : Read(path);
}

std::vector<double> BookmarkPositions(const std::wstring& path) {
    std::vector<double> positions;
    for (const Bookmark& bookmark : LoadBookmarks()) {
        if (SameFile(bookmark.path, path)) {
            positions.push_back(bookmark.position);
        }
    }
    return positions;
}

bool AddBookmark(const std::wstring& path, double position) {
    return Update([&](std::vector<Bookmark>& bookmarks) {
        for (const Bookmark& bookmark : bookmarks) {
            if (SameFile(bookmark.path, path) && std::abs(bookmark.position - position) < kSamePlaceSeconds) {
                return false;
            }
        }
        bookmarks.push_back({path, position});
        return true;
    });
}

void RemoveBookmark(const Bookmark& removed) {
    Update([&](std::vector<Bookmark>& bookmarks) {
        const auto end = std::remove_if(bookmarks.begin(), bookmarks.end(), [&](const Bookmark& bookmark) {
            return SameFile(bookmark.path, removed.path) && std::abs(bookmark.position - removed.position) < kExactSeconds;
        });
        const bool changed = end != bookmarks.end();
        bookmarks.erase(end, bookmarks.end());
        return changed;
    });
}

void RemoveBookmarksOf(const std::wstring& path) {
    Update([&](std::vector<Bookmark>& bookmarks) {
        const auto end = std::remove_if(bookmarks.begin(), bookmarks.end(), [&](const Bookmark& bookmark) { return SameFile(bookmark.path, path); });
        const bool changed = end != bookmarks.end();
        bookmarks.erase(end, bookmarks.end());
        return changed;
    });
}
