#pragma once

#include <afxwin.h>
#include <vector>
#include "HwidCollector.h"   // HwidEntry

// Read-only client for HWIDDriver.sys.
//
// Open() makes sure the kernel service exists and is running (HWIDDriver.sys must sit next to
// the executable), then opens \\.\HwidDrv and checks the protocol version. Query() returns the
// identifiers the driver read at kernel level. The only operations ever sent to the driver are the
// read-only queries declared in Shared\HwidDrvShared.h. Requires administrator rights.
//
// If this object installed the service itself, the destructor stops and removes it again;
// a service that was already installed is left as it was found.
class CDriverClient
{
public:
    CDriverClient() = default;
    ~CDriverClient();
    CDriverClient(const CDriverClient&) = delete;
    CDriverClient& operator=(const CDriverClient&) = delete;

    bool Open(CString& error);
    bool IsOpen() const { return m_device != INVALID_HANDLE_VALUE; }
    void Close();

    // Appends the driver's entries to `out` (category / property / value).
    bool Query(std::vector<HwidEntry>& out, CString& error);

private:
    bool EnsureServiceRunning(CString& error);
    void RemoveServiceIfOwned();

    HANDLE m_device = INVALID_HANDLE_VALUE;
    bool m_serviceCreated = false;   // installed by us -> removed by us
    bool m_serviceStarted = false;   // started by us   -> stopped by us
};
