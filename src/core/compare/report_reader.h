// Reads a report saved by the JSON exporter back into the in-memory model, so two saved
// reports can be compared. Validation is strict about what the comparison relies on (format
// marker, schema version, the types of every field it reads) and lenient about everything the
// format promises readers may ignore (unknown fields). It never throws and never guesses:
// damaged or newer files are refused with a plain-language reason.
#pragma once

#include <string_view>

#include "core/model.h"
#include "core/result.h"

namespace pchc::compare {

// Largest file the loaders accept. Real reports are well under 2 MB; this only stops an
// accidentally chosen huge file from exhausting memory.
inline constexpr std::size_t kMaxReportBytes = 64u * 1024u * 1024u;

// Parses the text of a JSON report. The error says what is wrong and, where it helps, where.
Result<Report> readReportJson(std::string_view json);

}  // namespace pchc::compare
