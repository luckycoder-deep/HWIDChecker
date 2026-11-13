#pragma once

#include <afxwin.h>

// Shared look & feel: palette, DPI-scaled fonts and anti-aliased drawing helpers.
namespace Theme
{
    // ------------------------------------------------------------ palette
    constexpr COLORREF kBg          = RGB(13, 14, 23);
    constexpr COLORREF kSurface     = RGB(22, 23, 36);
    constexpr COLORREF kSurfaceHi   = RGB(31, 32, 50);
    constexpr COLORREF kBorder      = RGB(42, 44, 66);
    constexpr COLORREF kField       = RGB(11, 12, 20);
    constexpr COLORREF kFieldBorder = RGB(50, 52, 78);
    constexpr COLORREF kText        = RGB(236, 237, 245);
    constexpr COLORREF kTextDim     = RGB(150, 153, 176);
    constexpr COLORREF kTextFaint   = RGB(98, 101, 126);
    constexpr COLORREF kOrange      = RGB(255, 140, 26);
    constexpr COLORREF kOrangeHi    = RGB(255, 165, 76);
    constexpr COLORREF kOrangeDark  = RGB(222, 112, 8);
    constexpr COLORREF kOrangeBg    = RGB(58, 36, 16);
    constexpr COLORREF kOrangeEdge  = RGB(112, 66, 26);
    constexpr COLORREF kGreen       = RGB(52, 211, 120);
    constexpr COLORREF kGreenBg     = RGB(17, 50, 34);
    constexpr COLORREF kRed         = RGB(255, 99, 99);
    constexpr COLORREF kRedBg       = RGB(58, 22, 26);
    constexpr COLORREF kRedEdge     = RGB(128, 44, 50);
    constexpr COLORREF kOnAccent    = RGB(26, 15, 4);

    // ------------------------------------------------------------ fonts
    enum class Font { Title, Subtitle, Tab, CardTitle, Body, Small, Caps, Mono, MonoSmall, Button, Count };

    constexpr UINT kLeft   = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX;
    constexpr UINT kCenter = DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX;
    constexpr UINT kRight  = DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX;

    void Init();      // call once after the process is DPI aware and GDI+ is started
    void Shutdown();

    int S(int px);            // scale a 96-DPI pixel value to the current DPI
    float Sf(float px);
    CFont* GetFont(Font f);
    int FontHeight(Font f);

    // ------------------------------------------------------------ drawing
    void RoundRect(CDC& dc, const CRect& r, int radius, COLORREF fill,
                   COLORREF border = CLR_INVALID, float borderWidth = 1.0f);
    void Circle(CDC& dc, int cx, int cy, int radius, COLORREF fill);
    void Text(CDC& dc, const CString& s, const CRect& r, Font f, COLORREF color, UINT format = kLeft);
    CSize Measure(CDC& dc, const CString& s, Font f);

    void CheckGlyph(CDC& dc, const CRect& box, COLORREF color);
    void RefreshGlyph(CDC& dc, const CRect& box, COLORREF color);
    void GamepadGlyph(CDC& dc, const CRect& box, COLORREF body, COLORREF accent);

    // Flicker-free WM_PAINT: draw into DC(), blitted to the window on destruction.
    class BufferedPaint
    {
    public:
        explicit BufferedPaint(CWnd* wnd);
        ~BufferedPaint();
        CDC& DC() { return m_mem; }
        const CRect& Rect() const { return m_rect; }

    private:
        CPaintDC m_paint;
        CDC m_mem;
        CBitmap m_bmp;
        CBitmap* m_old = nullptr;
        CRect m_rect;
    };
}
