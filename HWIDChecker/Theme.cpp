#include "Theme.h"
#include "Lang.h"

#include <algorithm>
#include <cmath>
#include <gdiplus.h>

#pragma comment(lib, "gdiplus.lib")

using namespace Gdiplus;

namespace Theme
{
    namespace
    {
        double g_scale = 1.0;
        CFont g_fonts[static_cast<int>(Font::Count)];
        int g_heights[static_cast<int>(Font::Count)] = {};

        Color ToColor(COLORREF c) { return Color(255, GetRValue(c), GetGValue(c), GetBValue(c)); }

        void MakeFont(HDC dc, Font id, int px, int weight, LPCWSTR face)
        {
            LOGFONTW lf = {};
            lf.lfHeight = -S(px);
            lf.lfWeight = weight;
            lf.lfCharSet = DEFAULT_CHARSET;
            lf.lfQuality = CLEARTYPE_QUALITY;
            wcscpy_s(lf.lfFaceName, face);

            CFont& f = g_fonts[static_cast<int>(id)];
            f.CreateFontIndirectW(&lf);

            HGDIOBJ old = SelectObject(dc, f.GetSafeHandle());
            TEXTMETRICW tm = {};
            GetTextMetricsW(dc, &tm);
            g_heights[static_cast<int>(id)] = tm.tmHeight;
            SelectObject(dc, old);
        }

        void AddRoundRect(GraphicsPath& p, REAL x, REAL y, REAL w, REAL h, REAL r)
        {
            REAL d = (std::min)({ r * 2, w, h });
            if (d <= 0.5f)
            {
                p.AddRectangle(RectF(x, y, w, h));
                return;
            }
            p.AddArc(x, y, d, d, 180, 90);
            p.AddArc(x + w - d, y, d, d, 270, 90);
            p.AddArc(x + w - d, y + h - d, d, d, 0, 90);
            p.AddArc(x, y + h - d, d, d, 90, 90);
            p.CloseFigure();
        }

        void Prepare(Graphics& g)
        {
            g.SetSmoothingMode(SmoothingModeAntiAlias);
            g.SetPixelOffsetMode(PixelOffsetModeHalf);
        }
    }

    int S(int px) { return static_cast<int>(std::lround(px * g_scale)); }
    float Sf(float px) { return static_cast<float>(px * g_scale); }
    CFont* GetFont(Font f) { return &g_fonts[static_cast<int>(f)]; }
    int FontHeight(Font f) { return g_heights[static_cast<int>(f)]; }

    void Init()
    {
        HDC dc = ::GetDC(nullptr);
        g_scale = GetDeviceCaps(dc, LOGPIXELSY) / 96.0;

        MakeFont(dc, Font::Title,     22, FW_BOLD,     L"Segoe UI");
        MakeFont(dc, Font::Subtitle,  12, FW_NORMAL,   L"Segoe UI");
        MakeFont(dc, Font::Tab,       14, FW_SEMIBOLD, L"Segoe UI");
        MakeFont(dc, Font::CardTitle, 15, FW_SEMIBOLD, L"Segoe UI");
        MakeFont(dc, Font::Body,      13, FW_NORMAL,   L"Segoe UI");
        MakeFont(dc, Font::Small,     12, FW_NORMAL,   L"Segoe UI");
        MakeFont(dc, Font::Caps,      11, FW_BOLD,     L"Segoe UI");
        MakeFont(dc, Font::Mono,      13, FW_NORMAL,   L"Consolas");
        MakeFont(dc, Font::MonoSmall, 12, FW_NORMAL,   L"Consolas");
        MakeFont(dc, Font::Button,    13, FW_BOLD,     L"Segoe UI");

        ::ReleaseDC(nullptr, dc);
    }

    void Shutdown()
    {
        for (CFont& f : g_fonts)
            f.DeleteObject();
    }

    // ------------------------------------------------------------ drawing

    void RoundRect(CDC& dc, const CRect& r, int radius, COLORREF fill, COLORREF border, float bw)
    {
        Graphics g(dc.GetSafeHdc());
        Prepare(g);

        if (fill != CLR_INVALID)
        {
            GraphicsPath p;
            AddRoundRect(p, (REAL)r.left, (REAL)r.top, (REAL)r.Width(), (REAL)r.Height(), (REAL)radius);
            SolidBrush b(ToColor(fill));
            g.FillPath(&b, &p);
        }
        if (border != CLR_INVALID)
        {
            const REAL h = bw / 2;
            GraphicsPath p;
            AddRoundRect(p, r.left + h, r.top + h, r.Width() - bw, r.Height() - bw, radius - h);
            Pen pen(ToColor(border), bw);
            g.DrawPath(&pen, &p);
        }
    }

    void Circle(CDC& dc, int cx, int cy, int radius, COLORREF fill)
    {
        Graphics g(dc.GetSafeHdc());
        Prepare(g);
        SolidBrush b(ToColor(fill));
        g.FillEllipse(&b, (REAL)(cx - radius), (REAL)(cy - radius), (REAL)(radius * 2), (REAL)(radius * 2));
    }

    void Text(CDC& dc, const CString& s, const CRect& r, Font f, COLORREF color, UINT format)
    {
        CFont* oldFont = dc.SelectObject(GetFont(f));
        const int oldExtra = dc.SetTextCharacterExtra(f == Font::Caps ? S(1) : 0);
        dc.SetTextColor(color);
        dc.SetBkMode(TRANSPARENT);
        CRect rc = r;
        dc.DrawText(Lang::Tr(s), &rc, format);
        dc.SetTextCharacterExtra(oldExtra);
        dc.SelectObject(oldFont);
    }

    CSize Measure(CDC& dc, const CString& s, Font f)
    {
        CFont* oldFont = dc.SelectObject(GetFont(f));
        const int oldExtra = dc.SetTextCharacterExtra(f == Font::Caps ? S(1) : 0);
        CSize size = dc.GetTextExtent(Lang::Tr(s));
        dc.SetTextCharacterExtra(oldExtra);
        dc.SelectObject(oldFont);
        return size;
    }

    void CheckGlyph(CDC& dc, const CRect& box, COLORREF color)
    {
        Graphics g(dc.GetSafeHdc());
        Prepare(g);
        const REAL w = (REAL)box.Width(), h = (REAL)box.Height();
        Pen pen(ToColor(color), w * 0.13f);
        pen.SetStartCap(LineCapRound);
        pen.SetEndCap(LineCapRound);
        pen.SetLineJoin(LineJoinRound);
        PointF pts[] = {
            PointF(box.left + w * 0.27f, box.top + h * 0.52f),
            PointF(box.left + w * 0.43f, box.top + h * 0.68f),
            PointF(box.left + w * 0.74f, box.top + h * 0.34f),
        };
        g.DrawLines(&pen, pts, 3);
    }

    void RefreshGlyph(CDC& dc, const CRect& box, COLORREF color)
    {
        Graphics g(dc.GetSafeHdc());
        Prepare(g);

        const REAL size = (REAL)(std::min)(box.Width(), box.Height());
        const REAL cx = box.left + box.Width() / 2.0f;
        const REAL cy = box.top + box.Height() / 2.0f;
        const REAL r = size * 0.32f;
        const REAL start = 45.0f, sweep = 285.0f;

        Pen pen(ToColor(color), Sf(1.8f));
        pen.SetStartCap(LineCapRound);
        pen.SetEndCap(LineCapRound);
        g.DrawArc(&pen, cx - r, cy - r, 2 * r, 2 * r, start, sweep);

        // Arrow head at the end of the arc, pointing along the direction of travel.
        const double a = (start + sweep) * 3.14159265358979 / 180.0;
        const REAL ex = cx + r * (REAL)std::cos(a), ey = cy + r * (REAL)std::sin(a);
        const REAL tx = -(REAL)std::sin(a), ty = (REAL)std::cos(a);   // tangent
        const REAL nx = (REAL)std::cos(a), ny = (REAL)std::sin(a);    // normal
        const REAL hs = size * 0.2f;
        PointF head[] = {
            PointF(ex + tx * hs, ey + ty * hs),
            PointF(ex + nx * hs * 0.6f, ey + ny * hs * 0.6f),
            PointF(ex - nx * hs * 0.6f, ey - ny * hs * 0.6f),
        };
        SolidBrush b(ToColor(color));
        g.FillPolygon(&b, head, 3);
    }

    void GamepadGlyph(CDC& dc, const CRect& box, COLORREF body, COLORREF accent)
    {
        Graphics g(dc.GetSafeHdc());
        Prepare(g);

        const REAL w = (REAL)box.Width();
        const REAL h = w * 0.6f;
        const REAL x = (REAL)box.left;
        const REAL y = box.top + (box.Height() - h) / 2.0f;

        GraphicsPath p;
        AddRoundRect(p, x, y, w, h, h * 0.45f);
        Pen pen(ToColor(body), Sf(2.5f));
        g.DrawPath(&pen, &p);

        // D-pad
        const REAL dx = x + w * 0.28f, dy = y + h * 0.5f, arm = w * 0.09f;
        pen.SetStartCap(LineCapRound);
        pen.SetEndCap(LineCapRound);
        g.DrawLine(&pen, dx - arm, dy, dx + arm, dy);
        g.DrawLine(&pen, dx, dy - arm, dx, dy + arm);

        // Buttons
        SolidBrush b(ToColor(accent));
        const REAL br = w * 0.045f;
        g.FillEllipse(&b, x + w * 0.66f - br, y + h * 0.42f - br, br * 2, br * 2);
        g.FillEllipse(&b, x + w * 0.76f - br, y + h * 0.58f - br, br * 2, br * 2);
    }

    // ------------------------------------------------------------ BufferedPaint

    BufferedPaint::BufferedPaint(CWnd* wnd)
        : m_paint(wnd)
    {
        wnd->GetClientRect(&m_rect);
        m_mem.CreateCompatibleDC(&m_paint);
        m_bmp.CreateCompatibleBitmap(&m_paint, (std::max)(1, m_rect.Width()), (std::max)(1, m_rect.Height()));
        m_old = m_mem.SelectObject(&m_bmp);
        m_mem.SetBkMode(TRANSPARENT);
    }

    BufferedPaint::~BufferedPaint()
    {
        m_paint.BitBlt(0, 0, m_rect.Width(), m_rect.Height(), &m_mem, 0, 0, SRCCOPY);
        m_mem.SelectObject(m_old);
    }
}
