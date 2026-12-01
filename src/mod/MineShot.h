#pragma once

#include <string>

#include <pl/Mod.hpp>

namespace mineshot {

struct Options {
    std::string outputDir;
    int keyCode = 132;
    bool deleteOriginal = false;
    bool logPaths = true;
    bool useButton = false;
};

bool install(ll::mod::NativeMod &self, const Options &opt);
void uninstall();

}
