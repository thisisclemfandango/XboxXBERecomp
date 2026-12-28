// saves, settings and rolling save backups: beside the exe with a portable marker, else under LOCALAPPDATA
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

#include "app/app.h"

namespace app {

namespace {

namespace fs = std::filesystem;

UserDataPaths g_paths;
bool g_ready = false;

std::string Narrow(std::wstring_view w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(size_t(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

bool IllegalNameChar(wchar_t c) {
    return c == L'<' || c == L'>' || c == L':' || c == L'"' || c == L'/' || c == L'\\' || c == L'|' || c == L'?' ||
           c == L'*';
}

fs::path LocalAppData() {
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", nullptr, 0);
    if (!n) return {};
    std::wstring buf(n, L'\0');
    DWORD got = GetEnvironmentVariableW(L"LOCALAPPDATA", buf.data(), n);
    if (!got || got >= n) return {};
    buf.resize(got);
    return buf;
}

std::string HddName() {
    std::wstring hdd = kGame.hdd ? kGame.hdd : L"hdd";
    if (Instance() > 1) hdd += std::to_wstring(Instance());
    return Narrow(hdd);
}

bool HasAnyFile(const fs::path& dir) {
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) return false;
    fs::recursive_directory_iterator it(dir, ec), end;
    if (ec) return false;
    for (; it != end; it.increment(ec)) {
        if (ec) return false;
        if (it->is_regular_file(ec) && !ec) return true;
    }
    return false;
}

bool CopyMissing(const fs::path& from, const fs::path& to) {
    std::error_code ec;
    if (!fs::exists(from, ec)) return true;
    if (fs::is_directory(from, ec)) {
        fs::create_directories(to, ec);
        if (ec) return false;
        fs::recursive_directory_iterator it(from, ec), end;
        if (ec) return false;
        for (; it != end; it.increment(ec)) {
            if (ec) return false;
            fs::path dest = to / fs::relative(it->path(), from, ec);
            if (ec) return false;
            if (it->is_directory(ec)) {
                fs::create_directories(dest, ec);
                if (ec) return false;
                continue;
            }
            if (!it->is_regular_file(ec) || fs::exists(dest, ec)) continue;
            fs::create_directories(dest.parent_path(), ec);
            fs::copy_file(it->path(), dest, ec);
            if (ec) return false;
        }
        return true;
    }
    if (fs::exists(to, ec)) return true;
    fs::create_directories(to.parent_path(), ec);
    fs::copy_file(from, to, ec);
    return !ec;
}

bool MigratePortable(const UserDataQuery& query, const UserDataPaths& paths) {
    std::error_code ec;
    fs::create_directories(paths.root, ec);
    if (ec) return false;
    if (!CopyMissing(query.exe_dir / query.hdd_name, paths.saves)) return false;
    if (!CopyMissing(query.exe_dir / query.settings_name, paths.settings)) return false;
    return true;
}

std::string SnapshotStamp() {
    SYSTEMTIME t{};
    GetLocalTime(&t);
    char name[40];
    std::snprintf(name, sizeof(name), "saves-%04u%02u%02u-%02u%02u%02u", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute,
                  t.wSecond);
    return name;
}

fs::path UniqueSnapshot(const fs::path& backups, const std::string& stamp) {
    fs::path dest = backups / stamp;
    std::error_code ec;
    for (int n = 2; fs::exists(dest, ec); n++) dest = backups / (stamp + "-" + std::to_string(n));
    return dest;
}

std::vector<fs::path> Snapshots(const fs::path& backups) {
    std::vector<fs::path> list;
    std::error_code ec;
    if (!fs::is_directory(backups, ec)) return list;
    for (const auto& e : fs::directory_iterator(backups, ec)) {
        if (!e.is_directory(ec)) continue;
        std::string name = e.path().filename().string();
        if (name.rfind("saves-", 0) == 0) list.push_back(e.path());
    }
    std::sort(list.begin(), list.end());
    return list;
}

void PruneSnapshots(const fs::path& backups, int keep) {
    if (keep < 0) keep = 0;
    std::vector<fs::path> list = Snapshots(backups);
    std::error_code ec;
    for (size_t i = 0; i + size_t(keep) < list.size(); i++) fs::remove_all(list[i], ec);
}

}  // namespace

std::string SanitizeGameDirName(std::wstring_view name) {
    std::wstring cleaned;
    cleaned.reserve(name.size());
    for (wchar_t c : name)
        if (!IllegalNameChar(c)) cleaned += c;
    while (!cleaned.empty() && (cleaned.back() == L'.' || cleaned.back() == L' ')) cleaned.pop_back();
    if (cleaned.empty()) return "XboxRecomp";
    return Narrow(cleaned);
}

UserDataPaths ResolveUserData(const UserDataQuery& query) {
    UserDataPaths paths;
    if (query.portable_marker) {
        paths.mode = UserDataMode::Portable;
        paths.root = query.exe_dir;
    } else {
        paths.mode = UserDataMode::External;
        paths.root = query.local_appdata / SanitizeGameDirName(query.game_name);
    }
    paths.saves = paths.root / query.hdd_name;
    paths.settings = paths.root / query.settings_name;
    paths.backups = paths.root / "save-backups";
    return paths;
}

void PrepareUserData() {
    UserDataQuery query;
    query.exe_dir = ExeDir();
    query.local_appdata = LocalAppData();
    if (kGame.name && kGame.name[0]) query.game_name = kGame.name;
    else if (kGame.short_title) query.game_name = kGame.short_title;
    query.settings_name = kGame.settings ? kGame.settings : "settings.toml";
    query.hdd_name = HddName();
    std::error_code ec;
    query.portable_marker = fs::exists(query.exe_dir / "portable", ec);

    UserDataPaths paths = ResolveUserData(query);
    if (paths.mode == UserDataMode::External) {
        bool migrated = !query.local_appdata.empty() && MigratePortable(query, paths);
        if (!migrated) {
            query.portable_marker = true;
            paths = ResolveUserData(query);
        }
    }
    fs::create_directories(paths.root, ec);
    g_paths = std::move(paths);
    g_ready = true;
}

const UserDataPaths& UserData() { return g_paths; }

std::filesystem::path UserDataDir() { return g_ready ? g_paths.root : ExeDir(); }

bool BackupSaves(const std::filesystem::path& saves, const std::filesystem::path& backups, int keep) {
    std::error_code ec;
    if (!fs::exists(saves, ec) || !HasAnyFile(saves)) return true;

    fs::create_directories(backups, ec);
    if (ec) return false;

    std::string stamp = SnapshotStamp();
    fs::path dest = UniqueSnapshot(backups, stamp);
    fs::path tmp = backups / (".tmp-" + dest.filename().string());
    fs::remove_all(tmp, ec);
    fs::copy(saves, tmp, fs::copy_options::recursive, ec);
    if (ec) {
        fs::remove_all(tmp, ec);
        return false;
    }
    fs::rename(tmp, dest, ec);
    if (ec) {
        fs::remove_all(tmp, ec);
        return false;
    }
    PruneSnapshots(backups, keep);
    return true;
}

}  // namespace app
