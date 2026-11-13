#include "TabPanels.h"
#include "resource.h"

using namespace Theme;

namespace
{
    CString PanelClass()
    {
        return AfxRegisterWndClass(0, ::LoadCursor(nullptr, IDC_ARROW));
    }
}

// ================================================================== Games

BEGIN_MESSAGE_MAP(CGamesPanel, CWnd)
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_SIZE()
END_MESSAGE_MAP()

BOOL CGamesPanel::Create(CWnd* parent, UINT id)
{
    if (!CWnd::Create(PanelClass(), L"", WS_CHILD | WS_CLIPCHILDREN, CRect(0, 0, 0, 0), parent, id))
        return FALSE;
    return m_addGame.Create(L10n(Str::AddGame), CFlatButton::Kind::Primary, this, IDC_BTN_ADD_GAME, kSurface);
}

void CGamesPanel::Relabel()
{
    if (m_addGame.GetSafeHwnd())
        m_addGame.SetWindowText(L10n(Str::AddGame));
    Invalidate(FALSE);
}

void CGamesPanel::OnSize(UINT type, int cx, int cy)
{
    CWnd::OnSize(type, cx, cy);

    // WM_SIZE arrives during CWnd::Create, before the button exists.
    if (!m_addGame.GetSafeHwnd())
        return;

    const int w = S(170), h = S(42);
    m_addGame.MoveWindow((cx - w) / 2, cy / 2 + S(44), w, h);
    Invalidate(FALSE);
}

void CGamesPanel::OnPaint()
{
    BufferedPaint bp(this);
    CDC& dc = bp.DC();
    const CRect& rc = bp.Rect();

    dc.FillSolidRect(rc, kBg);
    RoundRect(dc, CRect(rc.left, rc.top, rc.right - S(14), rc.bottom), S(14), kSurface, kBorder);

    const int cx = (rc.Width() - S(14)) / 2;
    const int cy = rc.Height() / 2;

    // Gamepad inside a soft orange circle
    Circle(dc, cx, cy - S(64), S(38), kOrangeBg);
    GamepadGlyph(dc, CRect(cx - S(26), cy - S(90), cx + S(26), cy - S(38)), kOrange, kGreen);

    Text(dc, L10n(Str::NoGames), CRect(0, cy - S(14), cx * 2, cy + S(10)), Font::CardTitle, kText, kCenter);
    Text(dc, L10n(Str::NoGamesDesc),
         CRect(0, cy + S(12), cx * 2, cy + S(32)), Font::Small, kTextDim, kCenter);
}

// ================================================================== Settings

BEGIN_MESSAGE_MAP(CSettingsPanel, CWnd)
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_LBUTTONDOWN()
    ON_WM_MOUSEMOVE()
    ON_WM_CAPTURECHANGED()
    ON_WM_SETCURSOR()
END_MESSAGE_MAP()

BOOL CSettingsPanel::Create(CWnd* parent, UINT id)
{
    m_rows = {
        { Str::SetStartTitle,   Str::SetStartDesc,   false },
        { Str::SetBackupTitle,  Str::SetBackupDesc,  true },
        { Str::SetUpdatesTitle, Str::SetUpdatesDesc, true },
        { Str::SetNotifyTitle,  Str::SetNotifyDesc,  true },
        { Str::SetLogTitle,     Str::SetLogDesc,     false },
    };
    return CWnd::Create(PanelClass(), L"", WS_CHILD | WS_CLIPCHILDREN, CRect(0, 0, 0, 0), parent, id);
}

// Language card on top: title + description on the left, a dropdown button on the right.
CRect CSettingsPanel::LanguageRect() const
{
    CRect rc;
    GetClientRect(&rc);
    return CRect(0, 0, rc.right - S(14), S(62));
}

CRect CSettingsPanel::LanguageButton() const
{
    const CRect card = LanguageRect();
    return CRect(card.right - S(20) - S(220), card.CenterPoint().y - S(18), card.right - S(20), card.CenterPoint().y + S(18));
}

CRect CSettingsPanel::LanguageItem(int i) const
{
    const CRect b = LanguageButton();
    const int h = S(36);
    const int top = b.bottom + S(6) + S(6) + i * h;   // list padding of 6
    return CRect(b.left + S(6), top, b.right - S(6), top + h);
}

int CSettingsPanel::HitLanguage(CPoint pt) const
{
    for (int i = 0; i < static_cast<int>(Language::Count); ++i)
        if (LanguageItem(i).PtInRect(pt))
            return i;
    return -1;
}

void CSettingsPanel::CloseList()
{
    if (!m_open)
        return;
    m_open = false;
    m_hoverItem = -1;
    if (GetCapture() == this)
        ReleaseCapture();
    Invalidate(FALSE);
}

void CSettingsPanel::OnCaptureChanged(CWnd* wnd)
{
    if (m_open)
    {
        m_open = false;
        m_hoverItem = -1;
        Invalidate(FALSE);
    }
    CWnd::OnCaptureChanged(wnd);
}

void CSettingsPanel::OnMouseMove(UINT flags, CPoint pt)
{
    if (m_open)
    {
        const int h = HitLanguage(pt);
        if (h != m_hoverItem)
        {
            m_hoverItem = h;
            Invalidate(FALSE);
        }
    }
    CWnd::OnMouseMove(flags, pt);
}

CRect CSettingsPanel::RowRect(int i) const
{
    CRect rc;
    GetClientRect(&rc);
    const int h = S(62), gap = S(8);
    const int top = LanguageRect().bottom + gap + i * (h + gap);
    return CRect(0, top, rc.right - S(14), top + h);
}

int CSettingsPanel::HitRow(CPoint pt) const
{
    for (int i = 0; i < static_cast<int>(m_rows.size()); ++i)
        if (RowRect(i).PtInRect(pt))
            return i;
    return -1;
}

void CSettingsPanel::OnPaint()
{
    BufferedPaint bp(this);
    CDC& dc = bp.DC();
    dc.FillSolidRect(bp.Rect(), kBg);

    // Language selector
    {
        const CRect r = LanguageRect();
        RoundRect(dc, r, S(12), kSurface, kBorder);
        const CRect btn = LanguageButton();
        Text(dc, L10n(Str::LanguageTitle), CRect(r.left + S(20), r.top + S(11), btn.left - S(16), r.top + S(32)), Font::Tab, kText);
        Text(dc, L10n(Str::LanguageDesc), CRect(r.left + S(20), r.top + S(32), btn.left - S(16), r.top + S(51)), Font::Small, kTextDim);
        RoundRect(dc, btn, S(9), kField, m_open ? kOrange : kFieldBorder);
        Text(dc, Lang::Name(Lang::Current()), CRect(btn.left + S(14), btn.top, btn.right - S(34), btn.bottom), Font::Small, kText);
        Text(dc, m_open ? L"\x25B4" : L"\x25BE", CRect(btn.right - S(32), btn.top, btn.right - S(8), btn.bottom), Font::Small, kTextDim, kCenter);
    }

    for (int i = 0; i < static_cast<int>(m_rows.size()); ++i)
    {
        const Row& row = m_rows[i];
        const CRect r = RowRect(i);
        RoundRect(dc, r, S(12), kSurface, kBorder);

        const CRect sw(r.right - S(64), r.CenterPoint().y - S(12), r.right - S(20), r.CenterPoint().y + S(12));
        Text(dc, L10n(row.title), CRect(r.left + S(20), r.top + S(11), sw.left - S(16), r.top + S(32)), Font::Tab, kText);
        Text(dc, L10n(row.description), CRect(r.left + S(20), r.top + S(32), sw.left - S(16), r.top + S(51)), Font::Small, kTextDim);

        // Toggle switch
        const int knob = sw.Height() - S(6);
        if (row.on)
        {
            RoundRect(dc, sw, sw.Height() / 2, kGreen);
            Circle(dc, sw.right - S(3) - knob / 2, sw.CenterPoint().y, knob / 2, RGB(255, 255, 255));
        }
        else
        {
            RoundRect(dc, sw, sw.Height() / 2, kField, kFieldBorder, Sf(1.2f));
            Circle(dc, sw.left + S(3) + knob / 2, sw.CenterPoint().y, knob / 2, kTextFaint);
        }
    }

    // Open list, drawn last so it covers the rows below the button
    if (m_open)
    {
        const CRect first = LanguageItem(0), last = LanguageItem(static_cast<int>(Language::Count) - 1);
        const CRect box(first.left - S(6), first.top - S(6), first.right + S(6), last.bottom + S(6));
        RoundRect(dc, box, S(12), kSurface, kBorder);
        for (int i = 0; i < static_cast<int>(Language::Count); ++i)
        {
            const CRect it = LanguageItem(i);
            const bool selected = i == static_cast<int>(Lang::Current());
            if (i == m_hoverItem)
                RoundRect(dc, it, S(8), kSurfaceHi);
            Text(dc, Lang::Name(static_cast<Language>(i)), CRect(it.left + S(12), it.top, it.right - S(30), it.bottom),
                 Font::Small, selected ? kOrange : kText);
            if (selected)
                Text(dc, L"\x2713", CRect(it.right - S(30), it.top, it.right - S(8), it.bottom), Font::Small, kOrange, kCenter);
        }
    }
}

void CSettingsPanel::OnLButtonDown(UINT flags, CPoint pt)
{
    if (m_open)
    {
        const int lang = HitLanguage(pt);
        CloseList();
        if (lang >= 0 && lang != static_cast<int>(Lang::Current()))
        {
            Lang::Set(static_cast<Language>(lang));
            Invalidate(FALSE);
            if (CWnd* parent = GetParent())
                parent->SendMessage(WM_LANGUAGE_CHANGED);
        }
        return;   // a click outside the list only closes it
    }
    if (LanguageButton().PtInRect(pt))
    {
        m_open = true;
        SetCapture();   // so a click anywhere else closes the list
        Invalidate(FALSE);
        return;
    }

    const int i = HitRow(pt);
    if (i >= 0)
    {
        m_rows[i].on = !m_rows[i].on;   // visual only; settings are not persisted yet
        InvalidateRect(RowRect(i), FALSE);
    }
    CWnd::OnLButtonDown(flags, pt);
}

BOOL CSettingsPanel::OnSetCursor(CWnd* wnd, UINT hitTest, UINT message)
{
    if (wnd == this && hitTest == HTCLIENT)
    {
        CPoint pt;
        GetCursorPos(&pt);
        ScreenToClient(&pt);
        if (m_open ? HitLanguage(pt) >= 0 : (HitRow(pt) >= 0 || LanguageButton().PtInRect(pt)))
        {
            ::SetCursor(::LoadCursor(nullptr, IDC_HAND));
            return TRUE;
        }
    }
    return CWnd::OnSetCursor(wnd, hitTest, message);
}
