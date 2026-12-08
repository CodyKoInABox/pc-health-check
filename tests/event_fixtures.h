// Event XML in the exact shape EvtRender(EvtRenderEventXml) produces, modelled on real
// Windows 10/11 records (values changed). Used by the event parsing and aggregation tests.
#pragma once

#include <string>

namespace pchc::test {

// `powerFields` replaces the default SleepInProgress / PowerButtonTimestamp items.
inline std::wstring kernelPower41(const wchar_t* time, const wchar_t* bugcheckDecimal,
                                  const wchar_t* powerFields = LR"(<Data Name='SleepInProgress'>0</Data><Data Name='PowerButtonTimestamp'>0</Data>)") {
    return std::wstring(LR"(<Event xmlns='http://schemas.microsoft.com/win/2004/08/events/event'><System><Provider Name='Microsoft-Windows-Kernel-Power' Guid='{331c3b3a-2005-44c2-ac5e-77220c37d6b4}'/><EventID>41</EventID><Version>8</Version><Level>1</Level><Task>63</Task><Opcode>0</Opcode><Keywords>0x8000400000000002</Keywords><TimeCreated SystemTime=')") +
           time + LR"('/><EventRecordID>12001</EventRecordID><Correlation/><Execution ProcessID='4' ThreadID='8'/><Channel>System</Channel><Computer>DESKTOP</Computer><Security UserID='S-1-5-18'/></System><EventData><Data Name='BugcheckCode'>)" +
           bugcheckDecimal + LR"(</Data><Data Name='BugcheckParameter1'>0x0</Data>)" + powerFields + LR"(</EventData></Event>)";
}

inline std::wstring bugCheck1001(const wchar_t* time, const wchar_t* param1) {
    return std::wstring(LR"(<Event xmlns='http://schemas.microsoft.com/win/2004/08/events/event'><System><Provider Name='Microsoft-Windows-WER-SystemErrorReporting' Guid='{ABCE23E7-DE45-4366-8631-84FA6C525952}' EventSourceName='BugCheck'/><EventID Qualifiers='16384'>1001</EventID><Version>0</Version><Level>2</Level><Task>0</Task><Opcode>0</Opcode><Keywords>0x80000000000000</Keywords><TimeCreated SystemTime=')") +
           time + LR"('/><EventRecordID>12010</EventRecordID><Correlation/><Execution ProcessID='0' ThreadID='0'/><Channel>System</Channel><Computer>DESKTOP</Computer><Security/></System><EventData><Data Name='param1'>)" +
           param1 + LR"(</Data><Data Name='param2'>C:\Windows\MEMORY.DMP</Data><Data Name='param3'>4b5a1c2d-0000</Data></EventData></Event>)";
}

inline std::wstring whea(const wchar_t* time, int eventId, int level, const wchar_t* errorSource) {
    return std::wstring(LR"(<Event xmlns='http://schemas.microsoft.com/win/2004/08/events/event'><System><Provider Name='Microsoft-Windows-WHEA-Logger' Guid='{c26c4f3c-3f66-4e99-8f8a-39405cfed220}'/><EventID>)") +
           std::to_wstring(eventId) + L"</EventID><Version>0</Version><Level>" + std::to_wstring(level) +
           LR"(</Level><Task>0</Task><Opcode>0</Opcode><Keywords>0x8000000000000000</Keywords><TimeCreated SystemTime=')" + time +
           LR"('/><EventRecordID>12020</EventRecordID><Correlation ActivityID='{0}'/><Execution ProcessID='3548' ThreadID='4'/><Channel>System</Channel><Computer>DESKTOP</Computer><Security UserID='S-1-5-19'/></System><EventData><Data Name='ErrorSource'>)" +
           errorSource + LR"(</Data><Data Name='ApicId'>0</Data><Data Name='MCABank'>5</Data><Data Name='ErrorType'>12</Data></EventData></Event>)";
}

// Classic (non-manifest) provider: unnamed EventData items.
inline std::wstring classic(const wchar_t* provider, int eventId, int level, const wchar_t* time,
                            const wchar_t* channel = L"System", const wchar_t* param1 = L"\\Device\\Harddisk1\\DR1") {
    return std::wstring(LR"(<Event xmlns='http://schemas.microsoft.com/win/2004/08/events/event'><System><Provider Name=')") + provider +
           LR"('/><EventID Qualifiers='49156'>)" + std::to_wstring(eventId) + L"</EventID><Level>" + std::to_wstring(level) +
           LR"(</Level><Task>0</Task><Keywords>0x80000000000000</Keywords><TimeCreated SystemTime=')" + time +
           LR"('/><EventRecordID>13000</EventRecordID><Channel>)" + channel +
           LR"(</Channel><Computer>DESKTOP</Computer><Security/></System><EventData><Data>)" + param1 +
           LR"(</Data><Binary>0000</Binary></EventData></Event>)";
}

}  // namespace pchc::test
