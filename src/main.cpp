#include "app/system/LaunchArgs.h"
#include "app/system/Paths.h"
#include "app/system/ProxyHttp.h"
#include "ui/imgui/screens/shell/ImGuiApp.h"

#if defined(_WIN32)
#include "app/system/Platform.h"
#else
#include <csignal>
#endif

int main(int argc, char** argv) {
    LaunchArgs::ParseResult parsed = LaunchArgs::parse(LaunchArgs::collect(argc, argv));
    if (!parsed.ok) {
        LaunchArgs::writeMessage(parsed.error + "\n\n" + LaunchArgs::usageText(), true);
        return 2;
    }
    if (parsed.options.showHelp) {
        LaunchArgs::writeMessage(LaunchArgs::usageText(), false);
        return 0;
    }
    if (parsed.options.showVersion) {
        LaunchArgs::writeMessage(LaunchArgs::versionText(), false);
        return 0;
    }

    LaunchArgs::set(parsed.options);
    if (!parsed.options.dataDir.empty()) {
        Paths::setDataDirectory(parsed.options.dataDir);
    }
    if (parsed.options.proxyMode == LaunchArgs::ProxyMode::Direct) {
        ProxyHttp::setOverride(ProxyHttp::OverrideMode::Direct);
    } else if (parsed.options.proxyMode == LaunchArgs::ProxyMode::Custom) {
        ProxyHttp::setOverride(ProxyHttp::OverrideMode::Custom, parsed.options.proxyUrl);
    }

#if defined(_WIN32)
    Platform::registerAppIdentity();
#else
    std::signal(SIGPIPE, SIG_IGN);
#endif
    return ImGuiApp::run();
}
