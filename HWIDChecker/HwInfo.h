#pragma once

#include <afxwin.h>
#include <functional>
#include <utility>
#include <vector>

// Read-only hardware details shown on the "Hardware" tab, grouped like the left menu:
// each category has one or more sections (one per device), each section is a list of property/value rows.
struct HwSection
{
    CString title;
    std::vector<std::pair<CString, CString>> rows;
};

struct HwCategory
{
    CString name;                    // menu label, e.g. "Disk Drives"
    int icon = 0;                    // index used by the panel to pick the menu icon
    std::vector<HwSection> sections;
};

// Number of categories CollectHardware() reads (the "All" menu item is not a category).
int HwCategoryCount();

// Reads every category. COM must be initialized on the calling thread.
// onProgress(done, total) is called after each category finished (from the calling thread).
std::vector<HwCategory> CollectHardware(const std::function<void(int, int)>& onProgress);

// Menu labels / icons without reading anything.
LPCWSTR HwCategoryName(int category);
int HwCategoryIcon(int category);

// A value an attacker could spoof (serials, hardware ids, MACs ...) found while reading a category,
// shown as a card of that category on the identifiers view.
#include "HwidCollector.h"
struct HwExtraId
{
    int category = 0;
    CString title;
    CString subtitle;
    CString value;
    ValueKind kind = ValueKind::Serial;
    CString origin;
};
std::vector<HwExtraId> HwExtraIdentifiers(const std::vector<HwCategory>& cats);

// Friendly names and descriptions of the physical Ethernet adapters (used to hide Wi-Fi and virtual MACs).
std::vector<CString> HwEthernetNames(const std::vector<HwCategory>& cats);
