#pragma once

#include <afxwin.h>
#include <vector>
#include "HwidCollector.h"   // HwidEntry

// One way of reading a single identifier, e.g. { "WMI Win32_BaseBoard", "AB12345", "" }.
// value is empty when the method returned nothing; note then says why.
struct SourceReading
{
    CString method;
    CString value;
    CString note;
    bool partial = false;   // value only contains the identifier (e.g. a combined device-ID string): matched by
                            // substring, and never reported as a mismatch
};

// One identifier together with every user-mode method that can read it.
// `reference` is what the kernel driver reported (empty if the driver is unavailable);
// readings are compared against it for display.
struct SourceGroup
{
    CString key;        // identifies the card this group belongs to (see SourceKeyForCard)
    CString title;
    CString subtitle;
    CString reference;
    std::vector<SourceReading> readings;
};

// Reads every identifier through several independent routes:
//   Win32 API, WMI, registry, SMBIOS firmware table, CPUID, and direct device IOCTLs
//   (storage query, NVMe IDENTIFY, ATA IDENTIFY, SMART, NDIS).
// `driver` is the entry list returned by the kernel driver and supplies each group's reference value.
// Read-only. COM must already be initialized on the calling thread.
std::vector<SourceGroup> CollectSourceGroups(const std::vector<HwidEntry>& driver);

// Fallback for a card the kernel driver could not read: returns the first non-empty reading from
// the card's groups, trying the methods from the lowest level (raw device / firmware / native API)
// up to the highest (WMI). `method` receives the name of the one that answered.
bool PickLowestLevelReading(const std::vector<SourceGroup>& groups, const CString& cardTitle,
                            CString& value, CString& method);

// Adds cards for adapters and physical disks that the driver missed (see HwidCollector.h).
// `driverSawAdapters` is true when the driver reported at least one network adapter.
void AddMissingFromSources(std::vector<Identifier>& ids, const std::vector<SourceGroup>& groups, bool driverSawAdapters);

// Key linking a card to its source groups: "Volume Serial Number|C", "MAC Address|<adapter name>",
// otherwise the card title (e.g. "Physical Disk 0", "Motherboard"). A card may own several groups
// (a MAC adapter has a current and a permanent one).
CString SourceKeyForCard(const CString& title, const CString& subtitle);

// How one reading relates to the group's kernel reference.
enum class ReadingState
{
    Match,       // equals the kernel value
    Mismatch,    // differs from the kernel value
    Empty,       // method returned nothing
    Unchecked,   // no kernel value to compare against
};
ReadingState ClassifyReading(const SourceGroup& group, const SourceReading& reading);

// The only restore this tool does: removes the "NetworkAddress" override a MAC changer writes into an
// adapter's registry key, which returns the adapter to its hardware address. With apply == false it only
// lists the adapters that have an override. It never writes a chosen value into any identifier.
std::vector<IdentifierOpResult> RestoreMacOverrides(bool apply);

// Comparison key: upper-case alphanumerics only, so "8C-EC-4B", "8C:EC:4B" and "8cec4b" are equal.
CString NormalizeForCompare(const CString& s);
