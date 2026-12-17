#include "ui/imgui/screens/shell/ImGuiApp.h"

#if defined(_WIN32)
#include "app/system/Platform.h"
#else
#include <csignal>
#endif

int main() {
#if defined(_WIN32)
    Platform::registerAppIdentity();
#else
    std::signal(SIGPIPE, SIG_IGN);
#endif
    return ImGuiApp::run();
}
