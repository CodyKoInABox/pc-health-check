// Rule ids that findings can carry besides the rules catalogue: the ones the collectors' own
// reports emit (memory, processor, system overview, lifetime). Kept here so the guide tests can
// check that every id has wording and a tip decision.
#pragma once

#include <string_view>
#include <vector>

namespace pchc::test {

struct ExtraRuleId {
    std::wstring_view id;
    bool description;  // Always Info, describes the PC; never an issue.
};

inline const std::vector<ExtraRuleId>& extraRuleIds() {
    static const std::vector<ExtraRuleId> ids = {
        {L"cpu.temperature", false},          {L"cpu.acpi-thermal-zone", false},  {L"cpu.virtualization", true},
        {L"memory.xmp-speed", false},         {L"memory.commit-peak", false},     {L"memory.no-pagefile", false},
        {L"memory.pagefile-small", false},    {L"memory.mixed-modules", false},   {L"memory.hardware-reserved", false},
        {L"memory.channels", true},           {L"lifetime.history", false},       {L"lifetime.fast-startup-uptime", false},
        {L"system.os", true},                 {L"system.uptime", true},           {L"system.machine", true},
        {L"system.firmware", true},           {L"system.tpm", true},              {L"system.cpu", true},
        {L"system.memory", true},
    };
    return ids;
}

}  // namespace pchc::test
