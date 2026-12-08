#include "core/storage/ata_attributes.h"

#include <cmath>
#include <cwchar>
#include <cwctype>

#include "core/text.h"

namespace pchc::storage {
namespace {

constexpr std::uint64_t kLow32 = 0xFFFF'FFFFull;

bool startsWithNoCase(const std::wstring& s, std::wstring_view prefix) {
    if (s.size() < prefix.size()) return false;
    for (std::size_t i = 0; i < prefix.size(); ++i)
        if (std::towupper(s[i]) != std::towupper(prefix[i])) return false;
    return true;
}

// Names every vendor agrees on (smartmontools' default attribute names).
const wchar_t* commonName(std::uint8_t id) {
    switch (id) {
        case 1: return L"Read Error Rate";
        case 2: return L"Throughput Performance";
        case 3: return L"Spin-Up Time";
        case 4: return L"Start/Stop Count";
        case 5: return L"Reallocated Sectors Count";
        case 7: return L"Seek Error Rate";
        case 8: return L"Seek Time Performance";
        case 9: return L"Power-On Hours";
        case 10: return L"Spin Retry Count";
        case 11: return L"Recalibration Retries";
        case 12: return L"Power Cycle Count";
        case 184: return L"End-to-End Error";
        case 187: return L"Reported Uncorrectable Errors";
        case 188: return L"Command Timeout";
        case 189: return L"High Fly Writes";
        case 190: return L"Airflow Temperature";
        case 191: return L"G-Sense Error Rate";
        case 192: return L"Power-off Retract Count";
        case 193: return L"Load/Unload Cycle Count";
        case 194: return L"Temperature";
        case 195: return L"Hardware ECC Recovered";
        case 196: return L"Reallocation Event Count";
        case 197: return L"Current Pending Sector Count";
        case 198: return L"Uncorrectable Sector Count";
        case 199: return L"UltraDMA CRC Error Count";
        case 200: return L"Write Error Rate";
        case 220: return L"Disk Shift";
        case 222: return L"Loaded Hours";
        case 223: return L"Load Retry Count";
        case 224: return L"Load Friction";
        case 226: return L"Load-in Time";
        case 254: return L"Free Fall Protection";
        default: return nullptr;
    }
}

const wchar_t* vendorName(std::uint8_t id, AtaVendor v) {
    switch (v) {
        case AtaVendor::Samsung:
            switch (id) {
                case 177: return L"Wear Leveling Count";
                case 179: return L"Used Reserved Block Count";
                case 181: return L"Program Fail Count";
                case 182: return L"Erase Fail Count";
                case 235: return L"POR Recovery Count";
                case 241: return L"Total LBAs Written";
                case 242: return L"Total LBAs Read";
                default: return nullptr;
            }
        case AtaVendor::Intel:
            switch (id) {
                case 233: return L"Media Wearout Indicator";
                case 241: return L"Host Writes (32 MiB units)";
                case 242: return L"Host Reads (32 MiB units)";
                default: return nullptr;
            }
        case AtaVendor::CrucialMicron:
            switch (id) {
                case 173: return L"Average Block-Erase Count";
                case 202: return L"Percent Lifetime Remaining";
                default: return nullptr;
            }
        case AtaVendor::Kingston:
            switch (id) {
                case 231: return L"SSD Life Left";
                case 241: return L"Lifetime Writes (GiB)";
                case 242: return L"Lifetime Reads (GiB)";
                default: return nullptr;
            }
        case AtaVendor::SanDisk:
            switch (id) {
                case 241: return L"Total Writes (GiB)";
                case 242: return L"Total Reads (GiB)";
                default: return nullptr;
            }
        case AtaVendor::Seagate:
            switch (id) {
                case 240: return L"Head Flying Hours";
                case 241: return L"Total LBAs Written";
                case 242: return L"Total LBAs Read";
                default: return nullptr;
            }
        default: return nullptr;
    }
}

// Life-remaining attributes whose *normalized* value is the percentage left.
bool isLifeAttribute(std::uint8_t id, AtaVendor v) {
    return (v == AtaVendor::Samsung && id == 177) || (v == AtaVendor::Intel && id == 233) ||
           (v == AtaVendor::CrucialMicron && id == 202) || (v == AtaVendor::Kingston && id == 231);
}

// Bytes per raw unit of 241/242 for vendors that document it; 0 = unknown.
double hostIoUnitBytes(AtaVendor v) {
    switch (v) {
        case AtaVendor::Samsung:
        case AtaVendor::Seagate: return 512.0;
        case AtaVendor::Intel: return 32.0 * 1024 * 1024;
        case AtaVendor::Kingston:
        case AtaVendor::SanDisk: return 1024.0 * 1024 * 1024;
        default: return 0.0;
    }
}

bool validNormalized(std::uint8_t v) { return v >= 1 && v <= 0xFD; }

std::wstring hex48(std::uint64_t v) { return hex(v, 12); }

Result<std::uint64_t> counter(std::uint64_t raw) {
    if (raw > kLow32)
        return Result<std::uint64_t>::fail(L"Raw value " + hex48(raw) +
                                           L" uses a vendor-specific encoding and is not interpreted");
    return raw;
}

std::wstring plural(std::uint64_t n, const wchar_t* one, const wchar_t* many) {
    return std::to_wstring(n) + L" " + (n == 1 ? one : many);
}

double round2(double v) { return std::round(v * 100.0) / 100.0; }

std::wstring fixed2(double v) {
    wchar_t buf[64];
    std::swprintf(buf, 64, L"%.2f", v);
    return buf;
}

}  // namespace

AtaVendor ataVendorFromModel(const std::wstring& model) {
    const auto digitAt = [&](std::size_t i) { return model.size() > i && std::iswdigit(model[i]); };
    if (startsWithNoCase(model, L"Samsung")) return AtaVendor::Samsung;
    if (startsWithNoCase(model, L"INTEL")) return AtaVendor::Intel;
    if (startsWithNoCase(model, L"Crucial") || startsWithNoCase(model, L"Micron") ||
        startsWithNoCase(model, L"MTFD") || (startsWithNoCase(model, L"CT") && digitAt(2)))
        return AtaVendor::CrucialMicron;
    if (startsWithNoCase(model, L"KINGSTON")) return AtaVendor::Kingston;
    if (startsWithNoCase(model, L"SanDisk")) return AtaVendor::SanDisk;
    if (startsWithNoCase(model, L"ST") && digitAt(2)) return AtaVendor::Seagate;
    if (startsWithNoCase(model, L"WDC") || startsWithNoCase(model, L"WD ")) return AtaVendor::WesternDigital;
    return AtaVendor::Unknown;
}

AtaDecoded decodeAtaAttributes(const AtaSmartData& data, const std::vector<AtaThreshold>* thresholds,
                               AtaVendor vendor) {
    AtaDecoded d;
    std::optional<Result<std::int64_t>> temp190;
    for (const AtaAttributeValue& a : data.attributes) {
        AtaAttributeRow row;
        row.id = a.id;
        row.current = a.current;
        row.worst = a.worst;
        row.raw = a.raw48();
        row.preFailure = a.flags & 1;
        if (thresholds)
            for (const AtaThreshold& t : *thresholds)
                if (t.id == a.id) row.threshold = t.threshold;
        const wchar_t* name = vendorName(a.id, vendor);
        if (!name) name = commonName(a.id);
        row.name = name ? name : L"Vendor-specific attribute";

        const std::uint64_t raw = row.raw;
        const auto setCounter = [&](std::optional<Result<std::uint64_t>>& slot, const wchar_t* one,
                                    const wchar_t* many) {
            slot = counter(raw);
            if (slot->ok()) row.decoded = plural(slot->value(), one, many);
        };
        switch (a.id) {
            case 5: setCounter(d.reallocated, L"sector", L"sectors"); break;
            case 187: setCounter(d.reportedUncorrectable, L"error", L"errors"); break;
            case 197: setCounter(d.pending, L"sector", L"sectors"); break;
            case 198: setCounter(d.offlineUncorrectable, L"sector", L"sectors"); break;
            case 199: setCounter(d.crcErrors, L"error", L"errors"); break;
            case 9:
                d.powerOnHours = raw & kLow32;
                row.decoded = plural(*d.powerOnHours, L"hour", L"hours");
                break;
            case 12:
                d.powerCycles = raw & kLow32;
                row.decoded = plural(*d.powerCycles, L"cycle", L"cycles");
                break;
            case 194:
            case 190: {
                const std::uint8_t c = a.raw[0];
                Result<std::int64_t> t = (c >= 1 && c <= 99)
                                             ? Result<std::int64_t>(std::int64_t{c})
                                             : Result<std::int64_t>::fail(L"Raw temperature byte " + std::to_wstring(c) +
                                                                          L" is not a plausible reading");
                if (t.ok()) row.decoded = std::to_wstring(c) + L" \u00b0C";
                (a.id == 194 ? d.temperatureC : temp190) = std::move(t);
                break;
            }
            default: break;
        }
        if (isLifeAttribute(a.id, vendor) && validNormalized(a.current) && a.current <= 100) {
            d.life = AtaLife{a.id, a.current};
            row.decoded = std::to_wstring(a.current) + L" % life remaining";
        }
        if ((a.id == 241 || a.id == 242) && hostIoUnitBytes(vendor) > 0) {
            const double gb = round2(static_cast<double>(raw) * hostIoUnitBytes(vendor) / 1e9);
            (a.id == 241 ? d.hostWrittenGb : d.hostReadGb) = gb;
            row.decoded = fixed2(gb) + L" GB";
        }
        row.failingNow = row.threshold && *row.threshold != 0 && validNormalized(*row.threshold) &&
                         validNormalized(a.current) && a.current <= *row.threshold;
        if (row.failingNow) d.failing.push_back(std::to_wstring(a.id) + L" " + row.name);
        d.rows.push_back(std::move(row));
    }
    if (d.temperatureC) d.temperatureAttributeId = 194;
    if ((!d.temperatureC || !d.temperatureC->ok()) && temp190) {
        d.temperatureC = std::move(temp190);
        d.temperatureAttributeId = 190;
    }
    return d;
}

}  // namespace pchc::storage
