
#include "mod/MineShot.h"

#include <pl/ModMenu.hpp>
#include <pl/memory/Hook.hpp>

#include <dlfcn.h>
#include <fcntl.h>
#include <sys/types.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <set>
#include <string>
#include <thread>

namespace fs = std::filesystem;

namespace {

constexpr const char *kModuleId = "mineshot.main";
constexpr const char *kButtonId = "mineshot.capture";

using OpenFn = int (*)(const char *, int, mode_t);
using FopenFn = FILE *(*)(const char *, const char *);
using RenameFn = int (*)(const char *, const char *);

OpenFn gOrigOpen = nullptr;
FopenFn gOrigFopen = nullptr;
RenameFn gOrigRename = nullptr;
pl::memory::HookHandle gHookOpen, gHookFopen, gHookRename;

ll::mod::NativeMod *gSelf = nullptr;
mineshot::Options gOpt;
std::atomic<bool> gActive{false};
bool gMenuRegistered = false;
std::mutex gMutex;
std::set<std::string> gPending;

thread_local bool tBusy = false;

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });
    return s;
}

bool isScreenshotPath(const char *p) {
    if (!p) return false;
    const std::string l = lower(p);
    if (l.find("/screenshots/") == std::string::npos) return false;
    if (!gOpt.outputDir.empty() && l.rfind(lower(gOpt.outputDir), 0) == 0) return false;
    auto ends = [&](const char *e) {
        const size_t n = std::strlen(e);
        return l.size() >= n && l.compare(l.size() - n, n, e) == 0;
    };
    return ends(".png") || ends(".jpg") || ends(".jpeg");
}

void logLine(const std::string &line) {
    if (!gOpt.logPaths) return;
    const bool was = tBusy;
    tBusy = true;
    std::ofstream f("/storage/emulated/0/Download/mineshot_log.txt", std::ios::app);
    if (f) f << line << '\n';
    tBusy = was;
}

fs::path uniqueDest(const fs::path &dir, const std::string &name) {
    fs::path dest = dir / name;
    std::error_code ec;
    for (int i = 1; fs::exists(dest, ec) && i < 1000; ++i) {
        const fs::path stem = fs::path(name).stem();
        const fs::path ext = fs::path(name).extension();
        dest = dir / (stem.string() + "_" + std::to_string(i) + ext.string());
    }
    return dest;
}

void copyJob(std::string src) {
    tBusy = true;
    std::error_code ec;

    uintmax_t last = 0;
    int stable = 0;
    for (int i = 0; i < 40 && stable < 2; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(400));
        const uintmax_t sz = fs::file_size(src, ec);
        if (ec) { ec.clear(); stable = 0; continue; }
        stable = (sz > 0 && sz == last) ? stable + 1 : 0;
        last = sz;
    }

    fs::create_directories(gOpt.outputDir, ec);
    const fs::path dest = uniqueDest(gOpt.outputDir, fs::path(src).filename().string());
    ec.clear();
    const bool ok = fs::copy_file(src, dest, fs::copy_options::none, ec);
    logLine(std::string("copy ") + src + " -> " + dest.string() + (ok ? " OK" : " FAIL: " + ec.message()));
    if (ok && gOpt.deleteOriginal) fs::remove(src, ec);

    {
        std::lock_guard<std::mutex> lk(gMutex);
        gPending.erase(src);
    }
    tBusy = false;
}

void noteWrite(const char *path, const char *how) {
    if (tBusy || !gActive || !isScreenshotPath(path)) return;
    {
        std::lock_guard<std::mutex> lk(gMutex);
        if (!gPending.insert(path).second) return;
    }
    logLine(std::string("seen via ") + how + ": " + path);
    std::thread(copyJob, std::string(path)).detach();
}

int hkOpen(const char *path, int flags, mode_t mode) {
    if ((flags & O_ACCMODE) != O_RDONLY) noteWrite(path, "open");
    return gOrigOpen(path, flags, mode);
}

FILE *hkFopen(const char *path, const char *mode) {
    if (mode && (std::strchr(mode, 'w') || std::strchr(mode, 'a') || std::strchr(mode, '+')))
        noteWrite(path, "fopen");
    return gOrigFopen(path, mode);
}

int hkRename(const char *from, const char *to) {
    const int r = gOrigRename(from, to);
    if (r == 0) noteWrite(to, "rename");
    return r;
}

template <class Fn>
bool hookSym(const char *name, void *detour, Fn *orig, pl::memory::HookHandle &h) {
    void *target = dlsym(RTLD_DEFAULT, name);
    if (!target) return false;
    h = pl::memory::HookHandle(target, detour, reinterpret_cast<void **>(orig),
                               pl::memory::HookPriority::Normal);
    return h.installed();
}

}

namespace mineshot {

bool install(ll::mod::NativeMod &self, const Options &opt) {
    gSelf = &self;
    gOpt = opt;
    auto &log = self.getLogger();

    std::error_code ec;
    fs::create_directories(gOpt.outputDir, ec);
    if (ec) log.warn("could not create {}: {}", gOpt.outputDir, ec.message());

    const bool a = hookSym("open", reinterpret_cast<void *>(&hkOpen), &gOrigOpen, gHookOpen);
    const bool b = hookSym("fopen", reinterpret_cast<void *>(&hkFopen), &gOrigFopen, gHookFopen);
    const bool c = hookSym("rename", reinterpret_cast<void *>(&hkRename), &gOrigRename, gHookRename);
    log.info("MineShot hooks: open={} fopen={} rename={}", a, b, c);
    gActive = a || b || c;

    if (opt.useButton) {
        pl::modmenu::ModuleBuilder(kModuleId, "MineShot")
            .modId(self.getId())
            .description("Saves screenshots to Pictures/MineShot")
            .defaultEnabled(true)
            .registerModule();

        pl::modmenu::ButtonBuilder(kButtonId, "MineShot")
            .modId(self.getId())
            .moduleId(kModuleId)
            .label("Shot")
            .androidKeyCode(gOpt.keyCode)
            .behavior(pl::modmenu::ButtonBehavior::Click)
            .registerButton();
        gMenuRegistered = true;
    }

    return gActive;
}

void uninstall() {
    gActive = false;
    gHookOpen.reset();
    gHookFopen.reset();
    gHookRename.reset();
    if (gMenuRegistered) {
        pl::modmenu::unregisterButton(kButtonId);
        pl::modmenu::unregisterModule(kModuleId);
        gMenuRegistered = false;
    }
}

}
