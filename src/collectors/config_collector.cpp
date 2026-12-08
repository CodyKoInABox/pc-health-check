#include "collectors/config_collector.h"

#include <cwctype>

#include "core/config/config_report.h"
#include "core/text.h"
#include "platform/com.h"
#include "platform/config_state.h"

namespace pchc {
namespace {

class ConfigCollector final : public Collector {
public:
    const CollectorInfo& info() const noexcept override {
        static constexpr CollectorInfo kInfo{L"config", L"Configuration and bottlenecks", Category::Configuration, Access::User,
                                             Intensity::Passive, 2};
        return kInfo;
    }

    void collect(const CollectContext& ctx, CollectorOutput& out) override {
        const auto step = [&](const wchar_t* what, double p) {
            ctx.step(what, p);
            return !ctx.cancelled();
        };
        config::ConfigInputs in;
        if (!step(L"Listing startup programs", 0.0)) return cancel(out);
        in.startup = platform::readStartupRegistryAndFolders();
        {
            const platform::ComApartment com;
            if (!step(L"Reading logon tasks", 0.25)) return cancel(out);
            if (com.ok()) {
                in.startup.push_back(platform::readLogonTasks());
            } else {
                in.startup.push_back({L"Task Scheduler (logon)", config::StartupKind::LogonTask,
                                      Result<std::vector<config::StartupEntry>>::fail(L"COM could not be initialized")});
            }
        }
        if (!step(L"Reading display modes", 0.6)) return cancel(out);
        in.displays = platform::readDisplays();
        in.graphics = platform::readGraphicsSettings();
        if (!step(L"Reading NVMe PCIe links", 0.85)) return cancel(out);
        in.nvme = platform::listNvmeLinks();

        out.components = config::buildConfigComponents(in);
        std::vector<std::wstring> gaps;
        if (!config::countStartup(in.startup).complete()) gaps.push_back(L"some startup places could not be read");
        if (!in.displays) gaps.push_back(L"no display mode");
        if (!in.nvme) gaps.push_back(L"no NVMe link data");
        if (!gaps.empty()) {
            out.outcome = RunOutcome::Partial;
            std::wstring msg = join(gaps, L"; ");
            msg[0] = static_cast<wchar_t>(towupper(msg[0]));
            out.message = msg + L" (see the Configuration tab for the reasons).";
        }
    }

private:
    static void cancel(CollectorOutput& out) { out.outcome = RunOutcome::Cancelled; }
};

}  // namespace

std::unique_ptr<Collector> createConfigCollector() { return std::make_unique<ConfigCollector>(); }

}  // namespace pchc
