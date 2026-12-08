// Interpreting the ATA SMART attribute table, conservatively.
//
// The table only standardizes the layout (id, normalized current/worst, threshold, 6 raw
// bytes); what each id means and how its raw bytes are encoded is up to the vendor. This
// module interprets:
//   * well-established counters (5, 187, 197, 198, 199) as raw48, but only while the value
//     fits in 32 bits: larger values mean the vendor packs several fields, so they are shown
//     raw and not judged;
//   * power-on hours (9) and power cycles (12) from the low 32 bits (Seagate packs extra
//     fields above them);
//   * temperature from raw byte 0 of 194, else 190, if it is plausible (1-99 C);
//   * SSD life (177, 233, 202, 231) and host writes/reads (241, 242) only for vendors whose
//     meaning and units are documented (smartmontools drive database, vendor data sheets).
// Everything else is listed with its raw value and no interpretation.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/result.h"
#include "core/storage/ata.h"

namespace pchc::storage {

enum class AtaVendor { Unknown, Samsung, Intel, CrucialMicron, Kingston, SanDisk, Seagate, WesternDigital };
AtaVendor ataVendorFromModel(const std::wstring& model);

struct AtaAttributeRow {
    std::uint8_t id = 0;
    std::wstring name;  // "Reallocated Sectors Count", or "Vendor-specific attribute".
    std::uint8_t current = 0, worst = 0;
    std::optional<std::uint8_t> threshold;  // Absent when thresholds could not be read.
    std::uint64_t raw = 0;
    std::wstring decoded;     // "3 sectors", "33 °C"; empty when the raw value is not interpreted.
    bool preFailure = false;  // Flags bit 0: the vendor marks the attribute as failure-predicting.
    bool failingNow = false;  // Valid current value at or below a non-zero threshold.
};

struct AtaLife {
    std::uint8_t attributeId = 0;
    std::uint8_t remainingPct = 0;
};

struct AtaDecoded {
    std::vector<AtaAttributeRow> rows;
    // nullopt: the drive has no such attribute. Failure: present but not interpretable.
    std::optional<Result<std::uint64_t>> reallocated, reportedUncorrectable, pending, offlineUncorrectable,
        crcErrors;
    std::optional<std::uint64_t> powerOnHours, powerCycles;
    std::optional<Result<std::int64_t>> temperatureC;
    std::uint8_t temperatureAttributeId = 0;  // 194 or 190: where temperatureC came from.
    std::optional<AtaLife> life;
    std::optional<double> hostWrittenGb, hostReadGb;
    std::vector<std::wstring> failing;  // "5 Reallocated Sectors Count" for each failingNow row.
};

// `thresholds` may be null when they could not be read; then nothing is reported as failing.
AtaDecoded decodeAtaAttributes(const AtaSmartData& data, const std::vector<AtaThreshold>* thresholds,
                               AtaVendor vendor);

}  // namespace pchc::storage
