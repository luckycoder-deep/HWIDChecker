#include "HwPanel.h"
#include "Lang.h"
#include "Theme.h"

#include <algorithm>
#include <gdiplus.h>

using namespace Theme;

namespace
{
    CString PanelClass()
    {
        return AfxRegisterWndClass(CS_DBLCLKS, ::LoadCursor(nullptr, IDC_ARROW));
    }

    // Outline icons for the menu (index 0 = All, then HwCategory::icon). Drawn on an 18 x 18 grid.
    void DrawMenuIcon(CDC& dc, int icon, const CRect& box, COLORREF color)
    {
        if (icon == 9)   // GPU: gamepad
        {
            GamepadGlyph(dc, box, color, color);
            return;
        }

        using namespace Gdiplus;
        Graphics g(dc.GetSafeHdc());
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(PixelOffsetModeHalf);

        Pen pen(Color(255, GetRValue(color), GetGValue(color), GetBValue(color)), Sf(1.4f));
        pen.SetStartCap(LineCapRound);
        pen.SetEndCap(LineCapRound);
        pen.SetLineJoin(LineJoinRound);
        SolidBrush fill(Color(255, GetRValue(color), GetGValue(color), GetBValue(color)));

        const REAL u = box.Width() / 18.0f, ox = (REAL)box.left, oy = (REAL)box.top;
        auto R = [&](REAL x, REAL y, REAL w, REAL h) { g.DrawRectangle(&pen, ox + x * u, oy + y * u, w * u, h * u); };
        auto L = [&](REAL x0, REAL y0, REAL x1, REAL y1) { g.DrawLine(&pen, ox + x0 * u, oy + y0 * u, ox + x1 * u, oy + y1 * u); };
        auto E = [&](REAL x, REAL y, REAL w, REAL h) { g.DrawEllipse(&pen, ox + x * u, oy + y * u, w * u, h * u); };
        auto Dot = [&](REAL x, REAL y, REAL r) { g.FillEllipse(&fill, ox + (x - r) * u, oy + (y - r) * u, 2 * r * u, 2 * r * u); };

        switch (icon)
        {
        case 0:  R(2, 2, 5.5f, 5.5f); R(10.5f, 2, 5.5f, 5.5f); R(2, 10.5f, 5.5f, 5.5f); R(10.5f, 10.5f, 5.5f, 5.5f); break;   // All
        case 1:  R(1.5f, 6, 15, 6); L(4.5f, 9, 9, 9); break;                                                                  // Disk
        case 2:  R(4, 4, 10, 10); R(7, 7, 4, 4);                                                                              // Motherboard (chip)
                 L(7, 1.5f, 7, 4); L(11, 1.5f, 11, 4); L(7, 14, 7, 16.5f); L(11, 14, 11, 16.5f);
                 L(1.5f, 7, 4, 7); L(1.5f, 11, 4, 11); L(14, 7, 16.5f, 7); L(14, 11, 16.5f, 11); break;
        case 3:  R(2.5f, 1.5f, 9, 15); L(2.5f, 6, 11.5f, 6); Dot(7, 12.5f, 1.1f); L(14, 4, 14, 14); break;                    // Chassis
        case 4:  R(1.5f, 3, 15, 12); L(1.5f, 6.5f, 16.5f, 6.5f); L(4, 10, 7, 10); L(4, 12.5f, 9, 12.5f); break;               // BIOS
        case 5:  E(1.5f, 1.5f, 15, 15); L(9, 8, 9, 12.5f); Dot(9, 5.4f, 0.9f); break;                                         // System info
        case 6:  R(1.5f, 4.5f, 15, 8); L(5, 7.5f, 5, 9.5f); L(9, 7.5f, 9, 9.5f); L(13, 7.5f, 13, 9.5f);                       // RAM
                 L(4, 12.5f, 4, 15); L(8, 12.5f, 8, 15); L(12, 12.5f, 12, 15); break;
        case 7:  R(3.5f, 3.5f, 11, 11); R(6.5f, 6.5f, 5, 5);                                                                  // CPU
                 L(6.5f, 1, 6.5f, 3.5f); L(11.5f, 1, 11.5f, 3.5f); L(6.5f, 14.5f, 6.5f, 17); L(11.5f, 14.5f, 11.5f, 17);
                 L(1, 6.5f, 3.5f, 6.5f); L(1, 11.5f, 3.5f, 11.5f); L(14.5f, 6.5f, 17, 6.5f); L(14.5f, 11.5f, 17, 11.5f); break;
        case 8:  R(3, 8, 12, 8.5f); g.DrawArc(&pen, ox + 5.5f * u, oy + 1.8f * u, 7 * u, 8.4f * u, 180.0f, 180.0f);          // TPM (padlock)
                 Dot(9, 12.2f, 1.1f); break;
        case 10: R(1.5f, 2.5f, 15, 10); L(6, 16, 12, 16); L(9, 12.5f, 9, 16); break;                                          // Monitor
        case 11: R(4.5f, 1.5f, 9, 6); L(9, 7.5f, 9, 11); L(3, 11, 15, 11); L(3, 11, 3, 14); L(9, 11, 9, 14); L(15, 11, 15, 14); // NIC
                 R(1.5f, 14, 3, 2.5f); R(7.5f, 14, 3, 2.5f); R(13.5f, 14, 3, 2.5f); break;
        case 12: L(2, 4, 16, 4); L(2, 8, 11, 8); L(2, 12, 7, 12); R(10.5f, 10.5f, 6, 5); break;                               // ARP
        default: E(2, 2, 14, 14); break;
        }
    }
}

BEGIN_MESSAGE_MAP(CHwPanel, CWnd)
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_SIZE()
    ON_WM_MOUSEWHEEL()
    ON_WM_LBUTTONDOWN()
    ON_WM_LBUTTONUP()
    ON_WM_CAPTURECHANGED()
    ON_WM_MOUSEMOVE()
    ON_WM_MOUSELEAVE()
    ON_WM_SETCURSOR()
END_MESSAGE_MAP()

BOOL CHwPanel::Create(CWnd* parent, UINT id)
{
    return CWnd::Create(PanelClass(), L"", WS_CHILD | WS_CLIPCHILDREN, CRect(0, 0, 0, 0), parent, id);
}

CRect CHwPanel::ItemRect(int i) const
{
    const int top = S(44) + i * S(32) - m_scroll;
    CRect rc;
    GetClientRect(&rc);
    return CRect(S(8), top, rc.right - S(8), top + S(30));
}

int CHwPanel::HitItem(CPoint pt) const
{
    if (pt.y < S(40))
        return -1;
    for (int i = 0; i < ItemCount(); ++i)
        if (ItemRect(i).PtInRect(pt))
            return i;
    return -1;
}

int CHwPanel::ContentHeight() const
{
    return S(44) + ItemCount() * S(32) + S(8);
}

void CHwPanel::ClampScroll()
{
    CRect rc;
    GetClientRect(&rc);
    const int max = (std::max)(0, ContentHeight() - rc.Height());
    m_scroll = (std::max)(0, (std::min)(m_scroll, max));
}

// Scrollbar thumb on the right edge, below the title; only when the list does not fit.
bool CHwPanel::ThumbRect(CRect& out) const
{
    CRect rc;
    GetClientRect(&rc);
    const int content = ContentHeight(), view = rc.Height();
    if (view <= 0 || content <= view)
        return false;
    const int trackTop = S(44), track = view - trackTop - S(6);
    const int thumb = (std::max)(S(30), MulDiv(track, view, content));
    const int top = trackTop + MulDiv(track - thumb, m_scroll, content - view);
    out = CRect(rc.right - S(7), top, rc.right - S(3), top + thumb);
    return true;
}

void CHwPanel::Select(int item)
{
    if (item < 0 || item >= ItemCount() || item == m_sel)
        return;
    m_sel = item;
    Invalidate(FALSE);
    if (GetParent())
        GetParent()->SendMessage(WM_HW_SECTION_CHANGED, item);   // the parent filters the cards; nothing is re-read
}

void CHwPanel::OnPaint()
{
    BufferedPaint bp(this);
    CDC& dc = bp.DC();
    const CRect& rc = bp.Rect();
    dc.FillSolidRect(rc, kBg);
    RoundRect(dc, rc, S(12), kSurface, kBorder);
    Text(dc, L"Hardware Sections", CRect(S(18), S(8), rc.right - S(8), S(40)), Font::CardTitle, kText);

    dc.SaveDC();
    dc.IntersectClipRect(S(2), S(40), rc.right - S(2), rc.bottom - S(2));
    for (int i = 0; i < ItemCount(); ++i)
    {
        const CRect r = ItemRect(i);
        if (r.bottom < S(40) || r.top > rc.bottom)
            continue;
        const bool sel = i == m_sel;
        const int nSel = i < (int)m_counts.size() ? m_counts[i].first : 0;
        const int nTotal = i < (int)m_counts.size() ? m_counts[i].second : 0;
        if (sel)
        {
            RoundRect(dc, r, S(8), kSurfaceHi);
            RoundRect(dc, CRect(r.left, r.top + S(5), r.left + S(3), r.bottom - S(5)), S(2), kOrange);
        }
        else if (i == m_hover)
            RoundRect(dc, r, S(8), kField);

        const COLORREF col = (sel || i == m_hover) ? kText : kTextDim;
        const int is = S(18);
        DrawMenuIcon(dc, i == 0 ? 0 : HwCategoryIcon(i - 1),
                     CRect(r.left + S(14), r.CenterPoint().y - is / 2, r.left + S(14) + is, r.CenterPoint().y + is / 2),
                     sel ? kOrange : col);

        CString label = Lang::Tr(i == 0 ? CString(L"All") : CString(HwCategoryName(i - 1)));
        label.MakeUpper();
        CString cnt;
        cnt.Format(L"(%d/%d)", nSel, nTotal);
        const int cntW = Measure(dc, cnt, Font::Small).cx;
        Text(dc, label, CRect(r.left + S(44), r.top, r.right - S(12) - cntW - S(6), r.bottom), Font::Small, col);
        Text(dc, cnt, CRect(r.right - S(12) - cntW, r.top, r.right - S(12), r.bottom), Font::Small,
             kTextFaint);
    }
    dc.RestoreDC(-1);

    CRect thumb;
    if (ThumbRect(thumb))
        RoundRect(dc, thumb, S(2), m_dragging ? kTextFaint : kBorder);
}

void CHwPanel::OnSize(UINT type, int cx, int cy)
{
    CWnd::OnSize(type, cx, cy);
    ClampScroll();
    Invalidate(FALSE);
}

BOOL CHwPanel::OnMouseWheel(UINT, short delta, CPoint)
{
    m_scroll -= S(48) * delta / WHEEL_DELTA;
    ClampScroll();
    Invalidate(FALSE);
    return TRUE;
}

void CHwPanel::OnLButtonUp(UINT flags, CPoint pt)
{
    if (m_dragging)
        ReleaseCapture();
    CWnd::OnLButtonUp(flags, pt);
}

void CHwPanel::OnCaptureChanged(CWnd* wnd)
{
    if (m_dragging)
    {
        m_dragging = false;
        Invalidate(FALSE);
    }
    CWnd::OnCaptureChanged(wnd);
}

void CHwPanel::OnLButtonDown(UINT flags, CPoint pt)
{
    CRect thumb;
    if (ThumbRect(thumb))
    {
        thumb.InflateRect(S(6), 0);
        if (thumb.PtInRect(pt))
        {
            m_dragging = true;
            m_dragStartY = pt.y;
            m_dragStartScroll = m_scroll;
            SetCapture();
            Invalidate(FALSE);
            return;
        }
    }
    const int hit = HitItem(pt);
    if (hit >= 0)
        Select(hit);
    CWnd::OnLButtonDown(flags, pt);
}

void CHwPanel::OnMouseMove(UINT flags, CPoint pt)
{
    if (m_dragging)
    {
        CRect rc, thumb;
        GetClientRect(&rc);
        if (ThumbRect(thumb))
        {
            const int range = rc.Height() - S(44) - S(6) - thumb.Height();
            const int maxScroll = ContentHeight() - rc.Height();
            if (range > 0)
            {
                m_scroll = m_dragStartScroll + MulDiv(pt.y - m_dragStartY, maxScroll, range);
                ClampScroll();
                Invalidate(FALSE);
            }
        }
        return;
    }
    if (!m_tracking)
    {
        TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, m_hWnd, 0 };
        m_tracking = TrackMouseEvent(&tme) != FALSE;
    }
    const int hover = HitItem(pt);
    if (hover != m_hover)
    {
        m_hover = hover;
        Invalidate(FALSE);
    }
    CWnd::OnMouseMove(flags, pt);
}

void CHwPanel::OnMouseLeave()
{
    m_tracking = false;
    if (m_hover != -1)
    {
        m_hover = -1;
        Invalidate(FALSE);
    }
    CWnd::OnMouseLeave();
}

BOOL CHwPanel::OnSetCursor(CWnd* wnd, UINT hitTest, UINT message)
{
    if (wnd == this && hitTest == HTCLIENT)
    {
        CPoint pt;
        GetCursorPos(&pt);
        ScreenToClient(&pt);
        if (HitItem(pt) >= 0)
        {
            ::SetCursor(::LoadCursor(nullptr, IDC_HAND));
            return TRUE;
        }
    }
    return CWnd::OnSetCursor(wnd, hitTest, message);
}
