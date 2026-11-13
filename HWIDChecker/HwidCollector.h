#pragma once

#include <afxwin.h>
#include <vector>

// One hardware identifier reading, e.g. { "Disk", "Disk 0 Serial", "S4EVNX0N123456" }.
// Category + Property form the unique key used when comparing snapshots.
struct HwidEntry
{
    CString category;
    CString property;
    CString value;
};

// Collects hardware/OS identifiers from WMI, Win32 APIs and the registry.
// COM must already be initialized on the calling thread.
std::vector<HwidEntry> CollectHwid();

// Format of an identifier value, used to generate a replacement that looks the same.
enum class ValueKind
{
    Hex,            // 8A73-E686, BFEBFBFF000906EA
    Guid,           // 24dbc13c-7c5a-4d55-bfd4-31d4b1ff46aa
    ComputerName,   // DESKTOP-7FNCIA9
    Mac,            // 8C-EC-4B-B4-8D-8D
    ProductId,      // 00331-10000-00001-AA673
    Serial,         // free-form alphanumeric serial number
};

// One card on the "All" tab, e.g. { "MachineGuid", "Windows installation identifier", "24dbc13c-..." }.
struct Identifier
{
    CString title;
    CString subtitle;
    CString value;
    ValueKind kind;
    CString origin;   // how `value` was read, e.g. "Kernel driver  •  NDIS OID_802_3_CURRENT_ADDRESS"
};

// Collects the identifiers shown as cards, in display order:
// volumes (all drives), MachineGuid, computer name, MAC addresses, product ID,
// motherboard, system UUID, BIOS, processor, physical disks.
// COM must already be initialized on the calling thread.
std::vector<Identifier> CollectIdentifiers();

// Builds the same cards from the entries returned by the kernel driver (DriverClient::Query).
// This is the primary data source of the "All" tab; CollectIdentifiers() is only the fallback
// used when the driver cannot be loaded.
std::vector<Identifier> IdentifiersFromDriver(const std::vector<HwidEntry>& entries);

// Adds a card for every fixed drive the driver did not report (it skips some, e.g. drives it
// cannot open), read through user mode instead. Keeps all volume cards first, ordered by letter.
void AddMissingVolumes(std::vector<Identifier>& ids);

// Same idea for network adapters and physical disks: adds a card for each one the user-mode
// readers can see but the driver did not report. The value is the lowest-level reading that
// answered. Adapters are only added when the driver reported none at all (it deliberately skips
// software adapters, so a partial list is not treated as a gap). Defined in HwidCollector.cpp,
// declared with the source types in HwidSources.h.

// Declared for format-taxonomy completeness only. This recovery/anti-spoof tool does
// not fabricate look-alike identifiers, so GenerateLike is intentionally left
// unimplemented (declaration without definition); calling it will not link.
CString GenerateLike(const CString& value, ValueKind kind);

// ---------------------------------------------------------------------------
// Declaration-only API (NO definitions anywhere): the structure other code can
// be written against. Calling any of these will not link until implemented.
// ---------------------------------------------------------------------------

// Snapshot of the identifiers as first read, kept so they can be restored later.
struct IdentifierSnapshot
{
    std::vector<Identifier> items;
    bool valid = false;
};

// Result of one operation on a single identifier.
struct IdentifierOpResult
{
    CString title;
    bool    ok = false;
    CString message;
};

// One generator per identifier type. Each returns a new value in the same format as `current`
// (pass the original/current value so length and style can be matched).
CString GenerateVolumeSerial(const CString& current);        // Volume Serial Number  (Hex, 8A73-E686)
CString GenerateMachineGuid(const CString& current);         // MachineGuid           (Guid)
CString GenerateComputerName(const CString& current);        // Computer Name         (ComputerName)
CString GenerateMacAddress(const CString& current);          // MAC Address           (Mac)
CString GenerateProductId(const CString& current);           // Windows Product ID    (ProductId)
CString GenerateMotherboardSerial(const CString& current);   // Motherboard           (Serial)
CString GenerateSystemUuid(const CString& current);          // System (UUID)         (Guid)
CString GenerateBiosSerial(const CString& current);          // BIOS                  (Serial)
CString GenerateProcessorId(const CString& current);         // Processor             (Hex)
CString GenerateDiskSerial(const CString& current);          // Physical Disk N       (Serial)

// Dispatches to the generator above that matches the identifier's title / kind.
CString GenerateChangedValue(const Identifier& original);

// Produce a changed identifier (same title/subtitle/kind, new value) for one identifier.
Identifier GenerateChangedIdentifier(const Identifier& original);

// Produce changed values for every identifier in the list.
std::vector<Identifier> GenerateChangedIdentifiers(const std::vector<Identifier>& originals);

// Apply the given (changed) identifiers.
std::vector<IdentifierOpResult> ApplyIdentifiers(const std::vector<Identifier>& changed);

// Capture / restore the original values.
IdentifierSnapshot CaptureOriginalIdentifiers();
std::vector<IdentifierOpResult> RestoreOriginalIdentifiers(const IdentifierSnapshot& snapshot);

// Re-read the current values.
std::vector<Identifier> RefreshIdentifiers();

// Generate a fresh set of changed values, replacing any previously generated set.
std::vector<Identifier> RegenerateIdentifiers(const std::vector<Identifier>& originals);
