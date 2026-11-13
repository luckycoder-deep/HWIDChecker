#pragma once

#include <afxwin.h>
#include <vector>
#include "HwidCollector.h"
#include "HwidSources.h"

// Turns the readings into findings: signs that an identifier has been spoofed. Display only.
//
// What it looks at:
//   * layer disagreement   - user-mode routes that differ from the kernel driver's value
//   * MAC                  - current address differs from the permanent one; locally administered / invalid address
//   * value sanity         - placeholder strings, all-zero / repeated values, malformed GUIDs, duplicate disk serials
//   * baseline             - value differs from the one saved on an earlier run
//   * stability            - the kernel driver returned a different value on a second read
//   * registry age         - MachineGuid key written long after Windows was installed
//   * cleaning evidence    - cleared event logs, recreated USN journal, empty Prefetch, machine IDs regenerated together
//   * firmware tables      - whole SMBIOS table compared between two routes, broken structure, invalid monitor EDID checksums
//   * driver integrity   - storage / NDIS / file-system dispatch redirected, abusable drivers loaded
//
// None of this can see a spoofer that rewrites the value consistently at every level (for example one
// that really changes the on-disk serial, or hooks below the kernel driver); the baseline helps there.

enum class Severity { Info, Warning, High };

struct Finding
{
    Severity severity = Severity::Info;
    CString key;    // card key (SourceKeyForCard); empty = applies to the whole machine
    CString text;
};

enum class Verdict
{
    NoSigns,     // nothing found
    Suspicious,  // warnings only
    Likely,      // at least one strong sign
    Limited,     // kernel driver not loaded: user-mode view only
};

struct Analysis
{
    std::vector<Finding> findings;
    Verdict verdict = Verdict::NoSigns;
    int high = 0;
    int warnings = 0;
    bool baselineCreated = false;

    CString Summary() const;                         // e.g. "DETECTABLE  •  3 FLAGS"
    std::vector<CString> CardFindings(const CString& key) const;   // texts for one card, strongest first
    Severity CardSeverity(const CString& key) const;
};

// What the analysis needs to know about one card (its final ORIGINAL value).
struct CardView
{
    CString key;
    CString title;
    CString value;
    ValueKind kind = ValueKind::Serial;
    const std::vector<SourceGroup>* sources = nullptr;
};

// `kernelA` / `kernelB` are two successive queries of the driver (B may be empty). The saved baseline is
// compared, or created on the first run.
Analysis Analyze(const std::vector<CardView>& cards, const std::vector<HwidEntry>& kernelA,
                 const std::vector<HwidEntry>& kernelB, bool driverOk);

// Overwrites the saved baseline with the current values.
bool SaveBaseline(const std::vector<CardView>& cards);

// All findings as text for a message box: machine-wide first, then per card.
CString DescribeFindings(const Analysis& analysis, const std::vector<CardView>& cards);
