#include "FlatButton.h"

using namespace Theme;

BEGIN_MESSAGE_MAP(CFlatButton, CButton)
    ON_WM_MOUSEMOVE()
    ON_WM_MOUSELEAVE()
    ON_WM_SETCURSOR()
    ON_WM_ERASEBKGND()
END_MESSAGE_MAP()

BOOL CFlatButton::Create(LPCWSTR text, Kind kind, CWnd* parent, UINT id, COLORREF background)
{
    m_kind = kind;
    m_background = background;
    return CButton::Create(text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, CRect(0, 0, 0, 0), parent, id);
}

void CFlatButton::DrawItem(LPDRAWITEMSTRUCT dis)
{
    CDC* target = CDC::FromHandle(dis->hDC);
    const CRect rc(0, 0, dis->rcItem.right - dis->rcItem.left, dis->rcItem.bottom - dis->rcItem.top);
    const bool pressed = (dis->itemState & ODS_SELECTED) != 0;

    CDC mem;
    mem.CreateCompatibleDC(target);
    CBitmap bmp;
    bmp.CreateCompatibleBitmap(target, rc.Width(), rc.Height());
    CBitmap* oldBmp = mem.SelectObject(&bmp);
    mem.FillSolidRect(rc, m_background);

    CString text;
    GetWindowText(text);

    switch (m_kind)
    {
    case Kind::Primary:
        RoundRect(mem, rc, S(12), pressed ? kOrangeDark : (m_hover ? kOrangeHi : kOrange));
        Text(mem, text, rc, Font::Button, kOnAccent, kCenter);
        break;

    case Kind::Outline:
        RoundRect(mem, rc, S(12), pressed ? kSurface : (m_hover ? kSurfaceHi : kSurface),
                  m_hover ? kOrange : kBorder, Sf(1.2f));
        Text(mem, text, rc, Font::Button, kText, kCenter);
        break;

    case Kind::Ghost:
        Text(mem, text, rc, Font::Button, m_hover ? kGreen : kTextDim, kCenter);
        break;

    case Kind::Link:
        // Left-aligned: DrawText's DT_RIGHT ignores the caps font's letter spacing.
        // The dialog sizes link buttons to fit their text exactly.
        Text(mem, text, rc, Font::Caps, m_hover ? kOrangeHi : kOrange, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        break;
    }

    target->BitBlt(dis->rcItem.left, dis->rcItem.top, rc.Width(), rc.Height(), &mem, 0, 0, SRCCOPY);
    mem.SelectObject(oldBmp);
}

void CFlatButton::OnMouseMove(UINT flags, CPoint pt)
{
    if (!m_hover)
    {
        m_hover = true;
        TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, m_hWnd, 0 };
        TrackMouseEvent(&tme);
        Invalidate(FALSE);
    }
    CButton::OnMouseMove(flags, pt);
}

void CFlatButton::OnMouseLeave()
{
    m_hover = false;
    Invalidate(FALSE);
    CButton::OnMouseLeave();
}

BOOL CFlatButton::OnSetCursor(CWnd*, UINT, UINT)
{
    ::SetCursor(::LoadCursor(nullptr, IDC_HAND));
    return TRUE;
}
