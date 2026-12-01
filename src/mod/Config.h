#pragma once

#include <string>
#include <string_view>

#include <pl/Config.hpp>

namespace clange_me {

struct ModConfig {
    int version = 1;
    bool enabled = true;
    std::string message = "Hello from clange_me";
    std::string outputDir = "/storage/emulated/0/Pictures/MineShot";
    int screenshotKeyCode = 132;
    bool deleteOriginal = false;
    bool logPaths = true;
    bool useButton = false;
};

nlohmann::json makeDefaultConfigJson();
nlohmann::json makeConfigSchemaJson();

} // namespace clange_me

template <> struct pl::config::Schema<clange_me::ModConfig> {
    static constexpr std::string_view title = "MineShot Config";
    static constexpr std::string_view description = {};

    static constexpr FieldSchema field(std::string_view name) {
        if (name == "version")
            return {.title = "Version", .readOnly = true};
        if (name == "enabled")
            return {.title = "Enabled", .description = "Turns MineShot on or off."};
        if (name == "message")
            return {.title = "Message", .description = "Message written when the mod is enabled."};
        if (name == "outputDir")
            return {.title = "Output folder", .description = "Where screenshots are copied to."};
        if (name == "screenshotKeyCode")
            return {.title = "Screenshot key code",
                    .description = "Android key code the button sends (132 = F2, 138 = F8)."};
        if (name == "deleteOriginal")
            return {.title = "Delete original",
                    .description = "Remove the copy in com.mojang/screenshots after copying."};
        if (name == "logPaths")
            return {.title = "Log paths", .description = "Write Download/mineshot_log.txt."};
        if (name == "useButton")
            return {.title = "Use button", .description = "Register the on-screen Shot button."};
        return {};
    }
};
