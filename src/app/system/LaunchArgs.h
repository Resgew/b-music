#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace LaunchArgs {

    enum class ProxyMode { Default, Direct, Custom };

    struct Options {
        bool showHelp = false;
        bool showVersion = false;
        bool startMinimized = false;
        bool startInTray = false;
        bool startMini = false;
        bool autoPlay = false;
        std::filesystem::path dataDir;
        ProxyMode proxyMode = ProxyMode::Default;
        std::string proxyUrl;
        std::vector<std::filesystem::path> files;
        std::vector<std::string> links;
    };

    struct ParseResult {
        bool ok = true;
        Options options;
        std::string error;
    };

    std::vector<std::string> collect(int argc, char** argv);
    ParseResult parse(const std::vector<std::string>& args);
    std::string usageText();
    std::string versionText();
    void writeMessage(const std::string& text, bool isError);
    void set(Options options);
    const Options& current();
}
