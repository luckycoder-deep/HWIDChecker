#include "HWIDChecker.h"
#include "HWIDCheckerDlg.h"
#include "Theme.h"

#include <afxdisp.h>
#include <gdiplus.h>

// Enable visual styles (Common Controls v6).
#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' " \
                        "version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

BEGIN_MESSAGE_MAP(CHWIDCheckerApp, CWinApp)
END_MESSAGE_MAP()

CHWIDCheckerApp theApp;

BOOL CHWIDCheckerApp::InitInstance()
{
    // Render crisply on high-DPI displays; all sizes are scaled through Theme::S().
    SetProcessDPIAware();

    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_WIN95_CLASSES };
    InitCommonControlsEx(&icc);

    CWinApp::InitInstance();

    if (!AfxOleInit())
    {
        AfxMessageBox(L"COM initialization failed.", MB_ICONERROR);
        return FALSE;
    }

    Gdiplus::GdiplusStartupInput gdiplusInput;
    Gdiplus::GdiplusStartup(&m_gdiplusToken, &gdiplusInput, nullptr);
    Theme::Init();

    CHWIDCheckerDlg dialog;
    m_pMainWnd = &dialog;
    dialog.DoModal();

    return FALSE;
}

int CHWIDCheckerApp::ExitInstance()
{
    Theme::Shutdown();
    if (m_gdiplusToken)
        Gdiplus::GdiplusShutdown(m_gdiplusToken);
    return CWinApp::ExitInstance();
}
