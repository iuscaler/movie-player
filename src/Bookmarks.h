#pragma once

#include <string>
#include <vector>

// A place in a file to come back to, set by the user. Kept in
// %APPDATA%\MoviePlayer\bookmarks.txt until the user removes it.
struct Bookmark {
    std::wstring path;  // The file's full path.
    double position = 0.0;  // Seconds.
};

// Every call reads the file again, so what another window added or removed is seen.
// Sorted by file, then by position.
std::vector<Bookmark> LoadBookmarks();
// The positions in one file, in order.
std::vector<double> BookmarkPositions(const std::wstring& path);
// False if the file already has one within a second of this position.
bool AddBookmark(const std::wstring& path, double position);
void RemoveBookmark(const Bookmark& bookmark);
void RemoveBookmarksOf(const std::wstring& path);
