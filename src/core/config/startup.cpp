#include "core/config/startup.h"

#include "core/text.h"

namespace pchc::config {

std::optional<bool> approvedEnabled(std::span<const std::uint8_t> data) {
    if (data.empty()) return std::nullopt;
    return (data[0] & 1u) == 0;
}

StartupCounts countStartup(const std::vector<StartupSource>& sources) {
    StartupCounts c;
    for (const StartupSource& s : sources) {
        if (!s.entries) {
            c.unreadable.push_back(s.label + L": " + s.entries.error());
            continue;
        }
        for (const StartupEntry& e : *s.entries) {
            if (!e.enabled) {
                ++c.disabled;
                continue;
            }
            ++c.enabled;
            switch (e.kind) {
                case StartupKind::RunKey:
                case StartupKind::RunOnceKey: ++c.runKeys; break;
                case StartupKind::StartupFolder: ++c.folders; break;
                case StartupKind::LogonTask: ++c.tasks; break;
            }
        }
    }
    return c;
}

std::wstring describeEntry(const StartupEntry& e) {
    std::wstring out = e.name;
    if (!e.command.empty() && e.command != e.name) out += L": " + e.command;
    if (!e.enabled) out += L" (disabled)";
    return out;
}

bool isWindowsTaskPath(std::wstring_view path) {
    constexpr std::wstring_view kPrefix = L"\\Microsoft\\";
    return path.size() >= kPrefix.size() && equalsNoCase(path.substr(0, kPrefix.size()), kPrefix);
}

}  // namespace pchc::config
