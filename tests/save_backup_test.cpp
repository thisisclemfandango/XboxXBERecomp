#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "app/app.h"
#include "audio/audio.h"
#include "core/input.h"
#include "core/input_tune.h"
#include "core/log.h"
#include "gpu/backend.h"

namespace fs = std::filesystem;

namespace {

int g_fails = 0;
fs::path g_exe_dir;

void Expect(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL %s\n", what);
        g_fails++;
    } else {
        std::printf("PASS %s\n", what);
    }
}

std::string ReadFile(const fs::path& path) {
    std::ifstream in(path);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

void WriteFile(const fs::path& path, const std::string& text) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path);
    out << text;
}

std::vector<fs::path> Snapshots(const fs::path& backups) {
    std::vector<fs::path> list;
    std::error_code ec;
    if (!fs::is_directory(backups, ec)) return list;
    for (const auto& e : fs::directory_iterator(backups, ec)) {
        std::string name = e.path().filename().string();
        if (e.is_directory(ec) && name.rfind("saves-", 0) == 0) list.push_back(e.path());
    }
    std::sort(list.begin(), list.end());
    return list;
}

bool SnapshotHas(const fs::path& snap, const fs::path& relative, const std::string& text) {
    return ReadFile(snap / relative) == text;
}

void TestRollingBackup() {
    fs::path root = g_exe_dir / "backup_case";
    fs::path saves = root / "hdd";
    fs::path backups = root / "save-backups";
    std::error_code ec;
    fs::remove_all(root, ec);

    Expect(app::BackupSaves(saves, backups), "missing saves dir skips cleanly");
    Expect(!fs::exists(backups), "missing saves dir creates no backups folder");

    fs::create_directories(saves);
    Expect(app::BackupSaves(saves, backups), "empty saves dir skips cleanly");
    Expect(!fs::exists(backups), "empty saves dir creates no backups folder");

    WriteFile(saves / "UDATA" / "save.dat", "slot-one");
    WriteFile(saves / "TDATA" / "cache.bin", "cache");
    Expect(app::BackupSaves(saves, backups), "backup succeeds when saves exist");
    auto snaps = Snapshots(backups);
    Expect(snaps.size() == 1, "one snapshot folder is created");
    if (!snaps.empty()) {
        Expect(SnapshotHas(snaps[0], fs::path("UDATA") / "save.dat", "slot-one"), "snapshot keeps save.dat");
        Expect(SnapshotHas(snaps[0], fs::path("TDATA") / "cache.bin", "cache"), "snapshot keeps nested files");
    }
    Expect(ReadFile(saves / "UDATA" / "save.dat") == "slot-one", "source saves stay unchanged");

    Expect(app::BackupSaves(saves, backups), "second backup on the same state succeeds");
    snaps = Snapshots(backups);
    Expect(snaps.size() == 2, "second backup adds another snapshot");
    Expect(ReadFile(saves / "UDATA" / "save.dat") == "slot-one", "rerun does not lose source saves");
    if (snaps.size() == 2) {
        Expect(SnapshotHas(snaps[0], fs::path("UDATA") / "save.dat", "slot-one"), "first snapshot still holds data");
        Expect(SnapshotHas(snaps[1], fs::path("UDATA") / "save.dat", "slot-one"), "second snapshot holds the same data");
    }

    fs::path oldest = snaps.empty() ? fs::path() : snaps.front();
    for (int i = 0; i < 4; i++) Expect(app::BackupSaves(saves, backups), "further backups succeed");
    snaps = Snapshots(backups);
    Expect(snaps.size() == 5, "retention keeps five snapshots");
    Expect(oldest.empty() || !fs::exists(oldest), "oldest snapshot past keep=5 is pruned");
    Expect(ReadFile(saves / "UDATA" / "save.dat") == "slot-one", "pruning leaves source saves unchanged");
    bool temps = false;
    if (fs::is_directory(backups, ec)) {
        for (const auto& e : fs::directory_iterator(backups, ec)) {
            std::string name = e.path().filename().string();
            if (name.rfind(".tmp-", 0) == 0) temps = true;
        }
    }
    Expect(!temps, "successful snapshots leave no temp folders");
}

void TestFmvScaleRoundTrip() {
    app::Get() = app::Settings{};
    Expect(app::Get().fmv_scale == app::FmvScale::FourByThree, "fresh fmv_scale is FourByThree");
    Expect(app::CurrentFmvScale() == app::FmvScale::FourByThree, "CurrentFmvScale defaults to FourByThree");

    fs::remove(g_exe_dir / "settings.toml");
    app::Load();
    Expect(app::Get().fmv_scale == app::FmvScale::FourByThree, "missing settings.toml keeps FourByThree");

    app::Get().fmv_scale = app::FmvScale::Fill;
    app::Save();
    std::string saved = ReadFile(g_exe_dir / "settings.toml");
    Expect(saved.find("fill") != std::string::npos, "Save writes fmv_scale fill");

    app::Get() = app::Settings{};
    app::Load();
    Expect(app::Get().fmv_scale == app::FmvScale::Fill, "fill round-trips through settings.toml");
    Expect(app::CurrentFmvScale() == app::FmvScale::Fill, "CurrentFmvScale reads Fill after load");

    app::Get().fmv_scale = app::FmvScale::FourByThree;
    app::Save();
    saved = ReadFile(g_exe_dir / "settings.toml");
    Expect(saved.find("4:3") != std::string::npos, "Save writes fmv_scale 4:3");
    app::Get() = app::Settings{};
    app::Get().fmv_scale = app::FmvScale::Fill;
    app::Load();
    Expect(app::Get().fmv_scale == app::FmvScale::FourByThree, "4:3 round-trips through settings.toml");

    {
        std::ofstream out(g_exe_dir / "settings.toml");
        out << "msaa = 4\n";
    }
    app::Get().fmv_scale = app::FmvScale::Fill;
    app::Load();
    Expect(app::Get().fmv_scale == app::FmvScale::Fill, "missing fmv_scale keeps the current value");

    {
        std::ofstream out(g_exe_dir / "settings.toml");
        out << "fmv_scale = \"widescreen\"\n";
    }
    app::Get().fmv_scale = app::FmvScale::Fill;
    app::Load();
    Expect(app::Get().fmv_scale == app::FmvScale::Fill, "unknown fmv_scale keeps the current value");

    app::FmvScale parsed = app::FmvScale::FourByThree;
    Expect(app::ParseFmvScale("Fill", parsed) && parsed == app::FmvScale::Fill, "ParseFmvScale accepts Fill");
    Expect(std::string(app::FmvScaleToml(app::FmvScale::FourByThree)) == "4:3", "FmvScaleToml writes 4:3");
    Expect(std::string(app::FmvScaleToml(app::FmvScale::Fill)) == "fill", "FmvScaleToml writes fill");
}

void TestUserDataPaths() {
    Expect(app::SanitizeGameDirName(L"Halo: Combat Evolved") == "Halo Combat Evolved",
           "sanitize strips Windows filename-illegal characters");
    Expect(app::SanitizeGameDirName(L"Title. .") == "Title", "sanitize strips trailing dots and spaces");
    Expect(app::SanitizeGameDirName(L"<>:\"/\\|?*") == "XboxRecomp", "sanitize empty result becomes XboxRecomp");
    Expect(app::SanitizeGameDirName(L"") == "XboxRecomp", "sanitize empty name becomes XboxRecomp");

    app::UserDataQuery query;
    query.exe_dir = g_exe_dir;
    query.local_appdata = g_exe_dir / "LocalAppData";
    query.game_name = L"Save:Backup*Test.";
    query.settings_name = "settings.toml";
    query.hdd_name = "hdd";
    query.portable_marker = false;

    app::UserDataPaths external = app::ResolveUserData(query);
    Expect(external.mode == app::UserDataMode::External, "no portable marker resolves External");
    Expect(external.root == query.local_appdata / "SaveBackupTest", "external root uses the sanitized game title");
    Expect(external.saves == external.root / "hdd", "saves sit under the external root");
    Expect(external.settings == external.root / "settings.toml", "settings sit under the external root");
    Expect(external.backups == external.root / "save-backups", "backups sit under the external root");

    query.portable_marker = true;
    app::UserDataPaths portable = app::ResolveUserData(query);
    Expect(portable.mode == app::UserDataMode::Portable, "portable marker resolves Portable");
    Expect(portable.root == query.exe_dir, "portable root is the exe dir");
    Expect(portable.saves == query.exe_dir / "hdd", "portable saves stay beside the exe");

    Expect(app::UserDataDir() == g_exe_dir, "UserDataDir is ExeDir before PrepareUserData");

    fs::path blocked = g_exe_dir / "blocked_local";
    WriteFile(blocked, "not-a-dir");
    SetEnvironmentVariableW(L"LOCALAPPDATA", blocked.c_str());
    WriteFile(g_exe_dir / "hdd" / "keep.dat", "portable-save");
    app::PrepareUserData();
    Expect(app::UserData().mode == app::UserDataMode::Portable, "unusable LOCALAPPDATA falls back to Portable");
    Expect(app::UserData().root == g_exe_dir, "portable fallback root is the exe dir");
    Expect(ReadFile(g_exe_dir / "hdd" / "keep.dat") == "portable-save", "portable fallback leaves original saves");
    Expect(app::UserDataDir() == g_exe_dir, "UserDataDir follows the prepared portable root");

    fs::path local_ok = g_exe_dir / "LocalAppDataOk";
    fs::create_directories(local_ok);
    SetEnvironmentVariableW(L"LOCALAPPDATA", local_ok.c_str());
    WriteFile(g_exe_dir / "settings.toml", "msaa = 4\n");
    app::PrepareUserData();
    fs::path migrated = local_ok / "SaveBackupTest";
    Expect(app::UserData().mode == app::UserDataMode::External, "writable LOCALAPPDATA resolves External");
    Expect(app::UserData().root == migrated, "migrated root uses the sanitized game title");
    Expect(ReadFile(migrated / "hdd" / "keep.dat") == "portable-save", "portable saves copy into the external root");
    Expect(ReadFile(g_exe_dir / "hdd" / "keep.dat") == "portable-save", "migration leaves the original saves");
    Expect(ReadFile(migrated / "settings.toml") == "msaa = 4\n", "portable settings copy into the external root");
    Expect(ReadFile(g_exe_dir / "settings.toml") == "msaa = 4\n", "migration leaves the original settings");

    WriteFile(g_exe_dir / "hdd" / "keep.dat", "newer-portable");
    app::PrepareUserData();
    Expect(ReadFile(migrated / "hdd" / "keep.dat") == "portable-save",
           "existing external saves are not overwritten by portable copies");
}

}  // namespace

const app::GameInfo app::kGame = {
    .title = L"save_backup_test",
    .short_title = L"save_backup_test",
    .name = L"Save:Backup*Test.",
    .log = "save_backup_test",
    .settings = "settings.toml",
    .splash = L"",
    .missing = L"",
};

namespace app {

std::filesystem::path ExeDir() { return g_exe_dir; }
int Instance() { return 0; }
void* Window() { return nullptr; }

}  // namespace app

namespace logx {

void Write(Level, const char*, ...) {}

}  // namespace logx

namespace audio {

void SetOutputMode(uint32_t) {}

}  // namespace audio

namespace gpu {

bool D3D12Supported() { return false; }
bool VulkanSupported() { return false; }

}  // namespace gpu

int main() {
    g_exe_dir = fs::temp_directory_path() / "xbe_save_backup_test";
    std::error_code ec;
    fs::remove_all(g_exe_dir, ec);
    fs::create_directories(g_exe_dir, ec);
    Expect(!ec && fs::is_directory(g_exe_dir), "temp ExeDir is ready");

    TestRollingBackup();
    TestFmvScaleRoundTrip();
    TestUserDataPaths();

    fs::remove_all(g_exe_dir, ec);
    if (g_fails) {
        std::printf("%d checks failed\n", g_fails);
        return 1;
    }
    std::printf("all checks passed\n");
    return 0;
}
