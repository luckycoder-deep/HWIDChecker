#pragma once

#include <afxwin.h>

class CHWIDCheckerApp : public CWinApp
{
public:
    BOOL InitInstance() override;
    int ExitInstance() override;

    DECLARE_MESSAGE_MAP()

private:
    ULONG_PTR m_gdiplusToken = 0;
};

extern CHWIDCheckerApp theApp;
