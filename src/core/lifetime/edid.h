// EDID base block (VESA E-EDID 1.3/1.4, 128 bytes) decoding: who made the monitor, its model
// name and the manufacture week and year it reports. Pure. The serial number descriptor is
// deliberately not decoded (reports never carry identifiers that are not needed).
#pragma once

#include <cstdint>
#include <span>
#include <string>

#include "core/result.h"

namespace pchc::lifetime {

struct EdidInfo {
    std::wstring manufacturerId;  // Three-letter PNP id, e.g. "SAM", "DEL".
    std::uint16_t productCode = 0;
    std::wstring modelName;       // Display product name descriptor (0xFC); empty when absent.
    int week = 0;                 // 1-54 when reported; 0 = not specified.
    int year = 0;                 // Manufacture year (or model year when `modelYear`).
    bool modelYear = false;       // Week byte 0xFF: the year is a model year, not a manufacture date.
    int versionMajor = 0, versionMinor = 0;
};

// Fails when the block is shorter than 128 bytes, the fixed header is wrong, the checksum does not
// add up, or the year is outside what EDID can encode (1990 + 0..255 is accepted only up to `maxYear`).
Result<EdidInfo> parseEdid(std::span<const std::uint8_t> bytes, int maxYear);

// "week 23 of 2019", "2019", "model year 2021"; empty when no date is usable.
std::wstring describeManufactureDate(const EdidInfo& e);

}  // namespace pchc::lifetime
