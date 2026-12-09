#include "core/dashboard/dashboard.h"

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <optional>

#include "core/cim.h"
#include "core/format.h"
#include "core/lifetime/lifetime_report.h"
#include "core/text.h"

namespace pchc::dashboard {
namespace {

constexpr wchar_t kDot[] = L" \u00B7 ";

// ---- Fact access -------------------------------------------------------------------------

const Component* byId(const Report& r, std::wstring_view id) {
    for (const Component& c : r.components)
        if (c.id == id) return &c;
    return nullptr;
}

std::vector<const Component*> byPrefix(const Report& r, std::wstring_view prefix) {
    std::vector<const Component*> out;
    for (const Component& c : r.components)
        if (std::wstring_view(c.id).starts_with(prefix)) out.push_back(&c);
    return out;
}

const Property* find(const Component* c, std::wstring_view key) {
    if (!c) return nullptr;
    for (const Property& p : c->properties)
        if (p.key == key) return &p;
    return nullptr;
}

std::optional<std::wstring> text(const Component* c, std::wstring_view key) {
    const Property* p = find(c, key);
    if (!p) return std::nullopt;
    if (const auto* s = std::get_if<std::wstring>(&p->value); s && !s->empty()) return *s;
    return std::nullopt;
}

std::optional<double> number(const Component* c, std::wstring_view key) {
    const Property* p = find(c, key);
    if (!p) return std::nullopt;
    if (const auto* i = std::get_if<std::int64_t>(&p->value)) return static_cast<double>(*i);
    if (const auto* d = std::get_if<double>(&p->value)) return *d;
    return std::nullopt;
}

std::optional<bool> flag(const Component* c, std::wstring_view key) {
    const Property* p = find(c, key);
    if (!p) return std::nullopt;
    if (const auto* b = std::get_if<bool>(&p->value)) return *b;
    return std::nullopt;
}

std::optional<std::wstring> unavailableReason(const Component* c, std::wstring_view key) {
    const Property* p = find(c, key);
    if (!p) return std::nullopt;
    if (const auto* u = std::get_if<Unavailable>(&p->value)) return u->reason;
    return std::nullopt;
}

// First non-empty text among components / keys.
std::optional<std::wstring> firstText(std::initializer_list<std::pair<const Component*, std::wstring_view>> where) {
    for (const auto& [c, k] : where)
        if (auto t = text(c, k)) return t;
    return std::nullopt;
}

std::optional<double> firstNumber(std::initializer_list<std::pair<const Component*, std::wstring_view>> where) {
    for (const auto& [c, k] : where)
        if (auto n = number(c, k)) return n;
    return std::nullopt;
}

std::wstring joinParts(const std::vector<std::wstring>& parts) {
    std::vector<std::wstring> kept;
    for (const auto& p : parts)
        if (!p.empty()) kept.push_back(p);
    return join(kept, kDot);
}

void eraseAll(std::wstring& s, std::wstring_view what) {
    for (std::size_t at; (at = s.find(what)) != std::wstring::npos;) s.erase(at, what.size());
}

// "Intel(R) Core(TM) i9-9900K CPU @ 3.60GHz" -> "Intel Core i9-9900K CPU @ 3.60GHz".
std::wstring tidyName(std::wstring s) {
    for (std::wstring_view mark : {L"(R)", L"(r)", L"(TM)", L"(tm)", L"\u00AE", L"\u2122"}) eraseAll(s, mark);
    std::wstring out;
    for (wchar_t ch : s)
        if (!(ch == L' ' && (out.empty() || out.back() == L' '))) out.push_back(ch);
    return std::wstring(trim(out));
}

// "Gigabyte Technology Co., Ltd." -> "Gigabyte".
std::wstring shortMaker(std::wstring s) {
    for (std::wstring_view suffix : {L" Technology Co., Ltd.", L" Co., Ltd.", L" Co.,Ltd.", L" COMPUTER INC.", L" Computer Inc.",
                                     L" Corporation", L" Inc.", L" Ltd.", L" International"}) {
        if (s.size() > suffix.size() && equalsNoCase(std::wstring_view(s).substr(s.size() - suffix.size()), suffix)) {
            s.resize(s.size() - suffix.size());
            break;
        }
    }
    return std::wstring(trim(s));
}

std::wstring mhzToGhz(double mhz) { return formatDecimal(mhz / 1000.0, 1) + L" GHz"; }

std::wstring years(double hours) { return formatDecimal(hours / 8766.0, 1) + L" years"; }

// ---- Health ------------------------------------------------------------------------------

template <class Pred>
std::vector<std::size_t> findingsWhere(const Report& r, Pred pred) {
    std::vector<std::size_t> out;
    for (std::size_t i = 0; i < r.findings.size(); ++i)
        if (pred(r.findings[i])) out.push_back(i);
    return out;
}

Health kind(Status s, std::wstring word) {
    Health h;
    h.status = s;
    h.word = std::move(word);
    return h;
}

// ---- Specs rows --------------------------------------------------------------------------

void processorRow(const Report& r, Section& s) {
    const Component* cpu = byId(r, L"cpu/processor");
    const Component* sys = byId(r, L"system/cpu");
    Row row{L"Processor", L"", {}, Target::Processor, L"CPUID / processor collector; Windows registry"};
    const auto name = firstText({{cpu, L"cpu.name"}, {sys, L"cpu.name"}});
    const auto cores = firstNumber({{cpu, L"cpu.cores"}, {sys, L"cpu.cores"}});
    const auto threads = firstNumber({{cpu, L"cpu.threads"}, {sys, L"cpu.threads"}});
    const auto base = firstNumber({{cpu, L"cpu.base_mhz"}, {sys, L"cpu.nominal_mhz"}});
    const auto boost = number(cpu, L"cpu.max_boost_mhz");
    std::wstring ct;
    if (cores && threads) ct = groupThousands(static_cast<std::int64_t>(*cores)) + L" cores / " + groupThousands(static_cast<std::int64_t>(*threads)) + L" threads";
    row.value = joinParts({name ? tidyName(*name) : L"Name not read", ct, base ? mhzToGhz(*base) + L" base" : L"",
                           boost ? L"up to " + mhzToGhz(*boost) : L""});
    row.health = healthFrom(r, findingsWhere(r, [](const Finding& f) { return f.category == Category::Processor || f.category == Category::Thermal; }));
    s.rows.push_back(std::move(row));
}

void boardRow(const Report& r, Section& s) {
    const Component* pc = byId(r, L"system/computer");
    const Component* fw = byId(r, L"system/firmware");
    Row row{L"Motherboard", L"", {}, Target::System, L"SMBIOS (board, BIOS); GetFirmwareType"};
    const auto maker = firstText({{pc, L"board.manufacturer"}, {pc, L"computer.manufacturer"}});
    const auto model = firstText({{pc, L"board.model"}, {pc, L"computer.model"}});
    std::wstring board;
    if (maker || model) board = std::wstring(trim((maker ? shortMaker(*maker) : L"") + L" " + model.value_or(L"")));
    const auto ver = text(fw, L"bios.version");
    const auto date = text(fw, L"bios.date");
    std::wstring bios;
    if (ver || date) bios = L"BIOS " + ver.value_or(L"") + (date ? (ver ? L" (" + *date + L")" : *date) : L"");
    row.value = joinParts({board.empty() ? L"Model not read" : board, bios, text(fw, L"firmware.mode").value_or(L"")});
    row.health = healthFrom(r, findingsWhere(r, [](const Finding& f) {
        return f.ruleId == L"config.bios-age" || f.ruleId == L"system.firmware" || f.ruleId == L"system.machine";
    }));
    s.rows.push_back(std::move(row));
}

void memoryRow(const Report& r, Section& s) {
    const Component* m = byId(r, L"system/memory");
    const Component* layout = byId(r, L"memory/layout");
    Row row{L"Memory", L"", {}, Target::Memory, L"GlobalMemoryStatusEx; SMBIOS type 17"};
    const auto gib = number(m, L"memory.installed_gib");
    std::wstring size = gib ? formatDecimal(*gib, std::fmod(*gib, 1.0) == 0 ? 0 : 1) + L" GB" : L"";
    if (auto type = text(m, L"memory.type")) size += (size.empty() ? L"" : L" ") + *type;
    const auto used = firstNumber({{layout, L"memory.modules_installed"}, {m, L"memory.slots_populated"}});
    const auto slots = firstNumber({{layout, L"memory.slots_total"}, {m, L"memory.slots_total"}});
    std::wstring mods;
    if (used && slots) mods = groupThousands(static_cast<std::int64_t>(*used)) + L" of " + groupThousands(static_cast<std::int64_t>(*slots)) + L" slots";
    const auto configured = number(m, L"memory.configured_mhz");
    const auto rated = number(m, L"memory.rated_mhz");
    std::wstring speed;
    if (configured) {
        speed = groupThousands(static_cast<std::int64_t>(*configured)) + L" MT/s";
        if (rated && *rated > *configured) speed += L" (rated " + groupThousands(static_cast<std::int64_t>(*rated)) + L" MT/s)";
    }
    row.value = joinParts({size.empty() ? L"Size not read" : size, mods, speed});
    row.health = healthFrom(r, findingsWhere(r, [](const Finding& f) { return f.category == Category::Memory; }));
    s.rows.push_back(std::move(row));
}

void graphicsRows(const Report& r, Section& s) {
    std::vector<const Component*> gpus;
    for (const Component* c : byPrefix(r, L"gpu/"))
        if (!lifetime::isSoftwareDisplayDevice(c->name)) gpus.push_back(c);
    std::size_t n = 0;
    for (const Component* g : gpus) {
        Row row{gpus.size() > 1 ? L"Graphics " + std::to_wstring(++n) : L"Graphics", L"", {}, Target::Graphics,
                L"DXGI; display driver properties; NVML when available"};
        const auto vram = number(g, L"gpu.dedicated_memory_mb");
        const auto driver = firstText({{g, L"gpu.nvidia_driver_version"}, {g, L"gpu.driver_version"}});
        const auto temp = number(g, L"gpu.temperature_c");
        row.value = joinParts({tidyName(g->name), vram && *vram >= 512 ? formatDecimal(*vram / 1024.0, 0) + L" GB" : L"",
                               driver ? L"driver " + *driver : L"", temp ? formatDecimal(*temp, 0) + L" \u00B0C" : L""});
        const std::wstring name = g->name;
        row.health = healthFrom(r, findingsWhere(r, [&](const Finding& f) {
            return (f.category == Category::Graphics && f.subject == name) || f.ruleId == L"stability.gpu-resets";
        }));
        s.rows.push_back(std::move(row));
    }
    if (gpus.empty())
        s.rows.push_back({L"Graphics", L"No graphics adapter in this report", healthFrom(r, {}), Target::Graphics, L""});
}

std::wstring diskLabel(const Component* d) {
    const auto n = number(d, L"disk.number");
    return n ? L"Disk " + std::to_wstring(static_cast<std::int64_t>(*n)) : d->name;
}

std::wstring diskModel(const Component* d) {
    if (auto m = text(d, L"disk.model"); m && *m != L"?") return *m;
    const std::wstring& name = d->name;
    const auto colon = name.find(L": ");
    if (colon != std::wstring::npos && name.substr(colon + 2) != L"?") return name.substr(colon + 2);
    return L"";
}

void diskRows(const Report& r, Section& s) {
    const auto disks = byPrefix(r, L"storage/disk");
    const auto volumes = byPrefix(r, L"storage/volume/");
    for (const Component* d : disks) {
        const std::wstring label = diskLabel(d);
        Row row{label, L"", {}, Target::Storage, L"Storage IOCTLs; NVMe SMART / Health log; ATA SMART"};
        const auto gb = number(d, L"disk.capacity_gb");
        std::wstring size = gb ? formatDecimal(*gb, 0) + L" GB" : L"";
        if (auto bus = text(d, L"disk.bus_type")) size += (size.empty() ? L"" : L" ") + *bus;
        std::wstring wear;
        if (auto used = number(d, L"nvme.percentage_used")) wear = formatDecimal(*used, 0) + L" % worn";
        else if (auto life = number(d, L"ata.ssd_life_remaining_pct")) wear = formatDecimal(*life, 0) + L" % life left";
        const auto temp = number(d, L"disk.temperature_c");
        const std::wstring model = diskModel(d);
        row.value = joinParts({model.empty() ? L"Model not reported" : model, size, wear, temp ? formatDecimal(*temp, 0) + L" \u00B0C" : L""});

        // Findings about the disk itself, its NVMe link, and the volumes that live on it.
        std::vector<std::wstring> volumeNames;
        for (const Component* v : volumes)
            if (auto on = text(v, L"volume.disks")) {
                for (std::size_t at = on->find(label); at != std::wstring::npos; at = on->find(label, at + 1)) {
                    const std::size_t end = at + label.size();
                    if (end == on->size() || !iswdigit((*on)[end])) {
                        volumeNames.push_back(v->name);
                        break;
                    }
                }
            }
        const std::wstring name = d->name;
        const auto own = [&](const Finding& f) {
            return (f.category == Category::Storage && f.subject == name) ||
                   (f.ruleId == L"config.nvme-link" && !model.empty() && f.subject == L"NVMe link: " + model);
        };
        row.health = healthFrom(r, findingsWhere(r, [&](const Finding& f) {
            return own(f) || (f.category == Category::Storage &&
                              std::find(volumeNames.begin(), volumeNames.end(), f.subject) != volumeNames.end());
        }));
        // Volume checks (free space) say nothing about the drive's health: without its own SMART data
        // the drive stays "not verified" unless a volume shows a problem.
        const bool hasOwn = !findingsWhere(r, own).empty();
        if (!hasOwn && severityRank(row.health.status) < 2) {
            row.health.status = Status::Unavailable;
            row.health.word = L"Not verified";
            if (auto why = unavailableReason(d, L"disk.health_data")) row.source = L"Health data: " + *why;
        }
        s.rows.push_back(std::move(row));
    }
    if (disks.empty()) s.rows.push_back({L"Storage", L"No drives in this report", healthFrom(r, {}), Target::Storage, L""});
}

void windowsRow(const Report& r, Section& s) {
    const Component* os = byId(r, L"system/os");
    Row row{L"Windows", L"", {}, Target::OsSecurity, L"Registry: HKLM\\SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion"};
    std::wstring name = text(os, L"os.name").value_or(L"Version not read");
    if (auto v = text(os, L"os.version")) name += L" " + *v;
    const auto build = text(os, L"os.build");
    const auto installed = text(os, L"os.install_date");
    row.value = joinParts({name, build ? L"build " + *build : L"", installed ? L"installed " + *installed : L""});
    row.health = healthFrom(r, findingsWhere(r, [](const Finding& f) {
        return f.category == Category::OsIntegrity || f.category == Category::Security;
    }));
    s.rows.push_back(std::move(row));
}

void networkRow(const Report& r, Section& s) {
    Row row{L"Network", L"", {}, Target::Network, L"GetIfTable2 / GetAdaptersAddresses"};
    std::vector<std::wstring> names, parts;
    for (const Component* a : byPrefix(r, L"network/")) {
        if (text(a, L"adapter.media") != L"Connected") continue;
        names.push_back(a->name);
        const auto kindText = text(a, L"adapter.kind");
        parts.push_back(tidyName(a->name) + (kindText ? L" (" + *kindText + L")" : L""));
    }
    if (parts.empty()) row.value = byPrefix(r, L"network/").empty() ? L"No network data in this report" : L"No adapter connected";
    else row.value = join(parts, kDot);
    row.health = healthFrom(r, findingsWhere(r, [&](const Finding& f) {
        if (!f.ruleId.starts_with(L"network.")) return false;
        return f.ruleId == L"network.overall" || std::find(names.begin(), names.end(), f.subject) != names.end();
    }));
    s.rows.push_back(std::move(row));
}

void stabilityRow(const Report& r, Section& s) {
    Row row{L"Stability", L"", {}, Target::Stability, L"System and Application event logs; crash dumps"};
    row.health = healthFrom(r, findingsWhere(r, [](const Finding& f) { return f.category == Category::Stability; }));
    std::size_t notable = 0;
    for (std::size_t i : row.health.findings) notable += severityRank(r.findings[i].status) >= 2 ? 1 : 0;
    if (notable > 0)
        row.value = r.findings[row.health.findings.front()].title + (notable > 1 ? L" (+" + std::to_wstring(notable - 1) + L" more)" : L"");
    else if (row.health.ok > 0)
        row.value = L"No blue screens, unexpected shutdowns or hardware errors found";
    else
        row.value = L"The event logs were not checked";
    s.rows.push_back(std::move(row));
}

// A device finding's title ("No driver is installed") does not say which device, so the device
// leads; other titles already carry what they are about.
std::wstring headline(const Finding& f) {
    if (f.ruleId.starts_with(L"devices.") && !f.subject.empty() && f.title.find(f.subject) == std::wstring::npos)
        return f.subject + L": " + f.title;
    return f.title;
}

void configurationRow(const Report& r, Section& s) {
    Row row{L"Settings and drivers", L"", {}, Target::Configuration, L"Configuration, devices, services and power checks"};
    row.health = healthFrom(r, findingsWhere(r, [](const Finding& f) { return f.category == Category::Configuration; }));
    std::size_t notable = 0;
    for (std::size_t i : row.health.findings) notable += severityRank(r.findings[i].status) >= 2 ? 1 : 0;
    if (notable > 0)
        row.value = headline(r.findings[row.health.findings.front()]) + (notable > 1 ? L" (+" + std::to_wstring(notable - 1) + L" more)" : L"");
    else if (row.health.ok > 0)
        row.value = L"No misconfigured drivers, services or settings found";
    else
        row.value = L"Not checked";
    s.rows.push_back(std::move(row));
}

// ---- Lifetime rows -----------------------------------------------------------------------

void uptimeRows(const Report& r, Section& s) {
    const Component* os = byId(r, L"system/os");
    const Component* up = byId(r, lifetime::kUptimeId);
    const Component* power = byId(r, L"power/settings");

    Row uptime{L"Uptime", L"", kind(Status::Info, L"Counter"), Target::Lifetime, L"GetTickCount64"};
    const auto running = text(os, L"os.uptime");
    const auto since = firstText({{os, L"os.last_boot"}, {up, L"lifetime.kernel_started"}});
    if (running || since) {
        uptime.value = joinParts({running.value_or(L""), since ? L"since " + *since : L""});
        const auto lastOn = text(up, L"lifetime.last_power_on");
        const auto lastKind = text(up, L"lifetime.last_power_on_kind");
        if (lastOn && since && *lastOn != *since && lastKind && lastKind->starts_with(L"Fast Startup"))
            uptime.value += std::wstring(kDot) + L"last power-on " + *lastOn + L" (Fast Startup)";
    } else {
        uptime = Row{L"Uptime", L"Not in this report", kind(Status::Unavailable, L"Unavailable"), Target::Lifetime, L""};
    }
    s.rows.push_back(std::move(uptime));

    const auto fast = up && flag(up, L"lifetime.fast_startup") ? flag(up, L"lifetime.fast_startup") : flag(power, L"power.fast_startup");
    if (fast)
        s.rows.push_back({L"Fast Startup",
                          *fast ? L"On: Shut down hibernates Windows, so uptime only restarts after Restart"
                                : L"Off: Shut down closes Windows completely",
                          kind(Status::Info, L"Setting"), Target::Lifetime, L"HiberbootEnabled"});

    if (auto installed = text(os, L"os.install_date")) {
        std::wstring value = *installed;
        if (installed->size() >= 10) {
            const auto y = parseInt64(std::wstring_view(*installed).substr(0, 4));
            const auto mo = parseInt64(std::wstring_view(*installed).substr(5, 2));
            const auto d = parseInt64(std::wstring_view(*installed).substr(8, 2));
            if (y && mo && d && r.finishedUnixMs > 0) {
                const double days = static_cast<double>(r.finishedUnixMs / 86'400'000 -
                                                        daysFromCivil(static_cast<int>(*y), static_cast<int>(*mo), static_cast<int>(*d)));
                if (days >= 0) value += std::wstring(kDot) + formatDecimal(days / 365.25, 1) + L" years ago";
            }
        }
        s.rows.push_back({L"Windows installed", value, kind(Status::Info, L"Recorded date"), Target::System,
                          L"Registry: InstallDate (an in-place upgrade keeps the original date)"});
    }
}

void historyRow(const Report& r, Section& s) {
    const Component* h = byId(r, lifetime::kHistoryId);
    if (!h) return;
    Row row{L"Power-on history", L"", kind(Status::Info, L"Event log (minimum)"), Target::Lifetime,
            L"System event log: start, sleep and shutdown events"};
    const auto awake = number(h, L"lifetime.awake_h");
    if (!awake) {
        row.value = unavailableReason(h, L"lifetime.awake_h").value_or(L"Not available");
        row.health = kind(Status::Unavailable, L"Unavailable");
    } else {
        const auto since = text(h, L"lifetime.log_since");
        const auto days = number(h, L"lifetime.log_days");
        const auto perDay = number(h, L"lifetime.awake_per_day_h");
        std::wstring lead = L"at least " + groupThousands(static_cast<std::int64_t>(std::llround(*awake))) + L" h awake";
        if (since) lead += L" since " + since->substr(0, 10);
        if (days) lead += L" (" + formatDecimal(*days, 0) + L" days" + (perDay ? L", " + formatDecimal(*perDay, 1) + L" h/day" : L"") + L")";
        const auto boots = number(h, L"lifetime.boots");
        const auto resumes = number(h, L"lifetime.resumes");
        row.value = joinParts({lead, boots ? groupThousands(static_cast<std::int64_t>(*boots)) + L" starts" : L"",
                               resumes ? groupThousands(static_cast<std::int64_t>(*resumes)) + L" resumes" : L""});
    }
    s.rows.push_back(std::move(row));
}

void diskLifetimeRows(const Report& r, Section& s) {
    for (const Component* d : byPrefix(r, L"storage/disk")) {
        Row row{diskLabel(d), L"", kind(Status::Info, L"Drive counter"), Target::Storage, L"The drive's own SMART / NVMe counters"};
        const auto hours = firstNumber({{d, L"nvme.power_on_hours"}, {d, L"ata.power_on_hours"}});
        const auto cycles = firstNumber({{d, L"nvme.power_cycles"}, {d, L"ata.power_cycles"}});
        const auto unsafe = number(d, L"nvme.unsafe_shutdowns");
        const auto written = firstNumber({{d, L"nvme.data_written_gb"}, {d, L"ata.host_written_gb"}});
        if (!hours && !cycles && !written) {
            row.value = unavailableReason(d, L"disk.health_data").value_or(L"This drive reports no lifetime counters");
            row.health = kind(Status::Unavailable, L"Unavailable");
        } else {
            row.value = joinParts({hours ? groupThousands(static_cast<std::int64_t>(*hours)) + L" h powered on (" + years(*hours) + L")" : L"",
                                   cycles ? groupThousands(static_cast<std::int64_t>(*cycles)) + L" power cycles" : L"",
                                   unsafe ? groupThousands(static_cast<std::int64_t>(*unsafe)) + L" unsafe shutdowns" : L"",
                                   written ? formatDecimal(*written / 1000.0, 1) + L" TB written" : L""});
        }
        const std::wstring model = diskModel(d);
        if (!model.empty()) row.item += L" (" + model + L")";
        s.rows.push_back(std::move(row));
    }
}

void gpuLifetimeRows(const Report& r, Section& s) {
    for (const Component* g : byPrefix(r, lifetime::kGpuIdPrefix)) {
        Row row{tidyName(g->name), L"", kind(Status::Info, L"Estimate"), Target::Lifetime,
                L"Estimate: Windows awake time (System event log) since the card was installed. No GPU records its own running hours."};
        const auto est = number(g, L"lifetime.gpu_on_hours_estimate");
        const auto from = text(g, L"lifetime.estimate_from");
        const auto installed = text(g, L"lifetime.device_first_installed");
        if (est) {
            row.value = joinParts({L"at least " + groupThousands(static_cast<std::int64_t>(std::llround(*est))) + L" h on" + (from ? L" since " + *from : L""),
                                   installed ? L"installed " + *installed : L""});
        } else {
            row.value = joinParts({unavailableReason(g, L"lifetime.gpu_on_hours_estimate").value_or(L"No estimate"),
                                   installed ? L"installed " + *installed : L""});
            row.health = kind(Status::Unavailable, L"Unavailable");
        }
        s.rows.push_back(std::move(row));
    }
}

void monitorRows(const Report& r, Section& s) {
    for (const Component* m : byPrefix(r, lifetime::kMonitorIdPrefix)) {
        const auto made = text(m, L"lifetime.monitor_made");
        const auto first = text(m, L"lifetime.device_first_installed");
        if (!made && !first) continue;
        s.rows.push_back({m->name, joinParts({made ? L"made " + *made : L"", first ? L"first connected " + *first : L""}),
                          kind(Status::Info, made ? L"EDID" : L"Recorded date"), Target::Lifetime, L"Monitor EDID; device install date"});
    }
}

}  // namespace

Health healthFrom(const Report& r, const std::vector<std::size_t>& findings) {
    Health h;
    h.findings = findings;
    std::stable_sort(h.findings.begin(), h.findings.end(), [&](std::size_t a, std::size_t b) {
        return severityRank(r.findings[a].status) > severityRank(r.findings[b].status);
    });
    for (std::size_t i : h.findings) {
        switch (r.findings[i].status) {
            case Status::Confirmed: ++h.confirmed; break;
            case Status::Possible: ++h.possible; break;
            case Status::Unavailable: ++h.unavailable; break;
            case Status::Ok:
            case Status::Info: ++h.ok; break;
        }
    }
    const auto count = [](std::size_t n, const wchar_t* one, const wchar_t* many) {
        return n == 1 ? std::wstring(one) : std::to_wstring(n) + L" " + many;
    };
    if (h.confirmed) {
        h.status = Status::Confirmed;
        h.word = count(h.confirmed, L"Problem", L"problems");
    } else if (h.possible) {
        h.status = Status::Possible;
        h.word = count(h.possible, L"Possible problem", L"possible problems");
    } else if (h.ok) {
        h.status = Status::Ok;
        h.word = L"Good";
        if (h.unavailable) h.word += L" (" + std::to_wstring(h.unavailable) + L" not verified)";
    } else if (h.unavailable) {
        h.status = Status::Unavailable;
        h.word = L"Not verified";
    } else {
        h.status = Status::Unavailable;
        h.word = L"Not checked";
    }
    return h;
}

Dashboard buildDashboard(const Report& r) {
    Dashboard d;
    Section specs{L"Specifications and health",
                  L"The main parts of this PC. The status of each part is the most serious finding about it: a problem, a possible "
                  L"problem, good, or not verified when the data could not be read. Nothing is scored.",
                  {}};
    processorRow(r, specs);
    boardRow(r, specs);
    memoryRow(r, specs);
    graphicsRows(r, specs);
    diskRows(r, specs);
    windowsRow(r, specs);
    networkRow(r, specs);
    stabilityRow(r, specs);
    configurationRow(r, specs);
    d.sections.push_back(std::move(specs));

    Section life{L"Uptime and lifetime",
                 L"How long this PC and its parts have been running. Drive counters are kept by the drives themselves. Event log "
                 L"figures only cover the period the System log still holds and are a minimum. A graphics card records no running "
                 L"hours, so its figure is an estimate.",
                 {}};
    uptimeRows(r, life);
    historyRow(r, life);
    diskLifetimeRows(r, life);
    gpuLifetimeRows(r, life);
    monitorRows(r, life);
    d.sections.push_back(std::move(life));
    return d;
}

std::wstring describeRow(const Report& r, const Row& row) {
    std::wstring out = row.item + L"\r\n" + row.value + L"\r\n\r\n";
    const bool isHealth = !row.health.findings.empty() || row.health.word == L"Not checked" || row.health.word == L"Not verified";
    out += (isHealth ? L"Status: " : L"Kind: ") + row.health.word + L"\r\n";
    for (std::size_t i : row.health.findings) {
        const Finding& f = r.findings[i];
        out += L"  [" + std::wstring(toString(f.status)) + L"] " + f.title;
        if (!f.subject.empty() && f.subject != row.item) out += L" (" + f.subject + L")";
        out += L"\r\n";
    }
    if (row.health.word == L"Not checked") out += L"  No check in this report produced a result for this part.\r\n";
    if (!row.source.empty()) out += L"\r\nSource: " + row.source + L"\r\n";
    out += L"\r\nDouble-click or press Enter to open the " + std::wstring(targetName(row.target)) + L" page.";
    return out;
}

std::wstring_view targetName(Target t) {
    switch (t) {
        case Target::System: return L"System";
        case Target::Processor: return L"Processor";
        case Target::Memory: return L"Memory";
        case Target::Storage: return L"Storage";
        case Target::Graphics: return L"GPU";
        case Target::Network: return L"Network";
        case Target::Stability: return L"Stability";
        case Target::OsSecurity: return L"Windows & Security";
        case Target::Configuration: return L"Configuration";
        case Target::Lifetime: return L"Uptime & lifetime";
        case Target::Power: return L"Power";
        case Target::Devices: return L"Devices";
        case Target::Services: return L"Services";
        case Target::Findings: return L"All findings";
        case Target::Log: return L"Scan log";
    }
    return L"";
}

std::wstring groupThousands(std::int64_t n) {
    const bool negative = n < 0;
    std::wstring digits = std::to_wstring(negative ? -n : n);
    for (int at = static_cast<int>(digits.size()) - 3; at > 0; at -= 3) digits.insert(static_cast<std::size_t>(at), 1, L',');
    return negative ? L"-" + digits : digits;
}

}  // namespace pchc::dashboard
