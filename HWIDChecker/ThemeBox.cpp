#include "ThemeBox.h"
#include "FlatButton.h"
#include "Lang.h"

#include <algorithm>
#include <dwmapi.h>

#pragma comment(lib, "dwmapi.lib")

using Theme::S;

namespace
{
    constexpr UINT IDC_TB_COPY = 5001;
    constexpr DWORD kDwmDarkMode = 20;
    constexpr DWORD kDwmCaptionColor = 35;
    constexpr DWORD kDwmTextColor = 36;

    constexpr UINT kWrap = DT_LEFT | DT_TOP | DT_WORDBREAK | DT_NOPREFIX;

    struct Row
    {
        Severity sev = Severity::Info;
        CString where;
        CString text;
        int height = 0;
    };

    int WrapHeight(CDC& dc, const CString& s, int width, Theme::Font f)
    {
        CFont* old = dc.SelectObject(Theme::GetFont(f));
        CRect rc(0, 0, (std::max)(10, width), 0);
        dc.DrawText(Lang::Tr(s), &rc, kWrap | DT_CALCRECT);
        dc.SelectObject(old);
        return rc.Height();
    }

    const wchar_t* SeverityName(Severity s)
    {
        return s == Severity::High ? L"HIGH" : (s == Severity::Warning ? L"WARNING" : L"NOTE");
    }

    void SeverityColors(Severity s, COLORREF& fill, COLORREF& edge, COLORREF& text)
    {
        switch (s)
        {
        case Severity::High:    fill = Theme::kRedBg;     edge = Theme::kRedEdge;    text = Theme::kRed;     break;
        case Severity::Warning: fill = Theme::kOrangeBg;  edge = Theme::kOrangeEdge; text = Theme::kOrange;  break;
        default:                fill = Theme::kSurfaceHi; edge = Theme::kBorder;     text = Theme::kTextDim; break;
        }
    }
}

// ==================================================================== dialog

class CThemeDialog : public CDialog
{
public:
    explicit CThemeDialog(CWnd* parent) : m_parent(parent) {}

    INT_PTR Run(const CString& title);

    // Message mode
    CString m_text;
    ThemeBox::Icon m_icon = ThemeBox::Icon::Info;
    ThemeBox::Buttons m_buttons = ThemeBox::Buttons::Ok;

    // Table mode
    bool m_table = false;
    std::vector<Row> m_rows;
    CString m_summary;
    CString m_counts;
    COLORREF m_verdictFill = Theme::kSurface, m_verdictEdge = Theme::kBorder, m_verdictText = Theme::kText;

protected:
    BOOL OnInitDialog() override;

    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC*) { return TRUE; }
    afx_msg BOOL OnMouseWheel(UINT flags, short delta, CPoint pt);
    afx_msg void OnLButtonDown(UINT flags, CPoint pt);
    afx_msg void OnLButtonUp(UINT flags, CPoint pt);
    afx_msg void OnMouseMove(UINT flags, CPoint pt);
    afx_msg void OnYes() { EndDialog(IDYES); }
    afx_msg void OnNo() { EndDialog(IDNO); }
    afx_msg void OnCopy();
    DECLARE_MESSAGE_MAP()

private:
    void LayoutMessage(CDC& dc);
    void LayoutTable(CDC& dc);
    void PlaceButtons();
    void PaintMessage(CDC& dc);
    void PaintTable(CDC& dc);
    int  MaxScroll() const { return (std::max)(0, m_total - m_bodyRect.Height()); }
    bool ThumbRect(CRect& out) const;
    void SetScroll(int y);

    CWnd* m_parent;
    std::vector<BYTE> m_tmpl;
    CFlatButton m_b1, m_b2;
    int m_cw = 0, m_ch = 0;
    int m_pad = 0;

    // message layout
    CRect m_iconRect, m_textRect;

    // table layout
    CRect m_chipRect, m_countsRect, m_tableRect, m_bodyRect;
    int m_headerH = 0;
    int m_colSev = 0, m_colSevW = 0, m_colItem = 0, m_colItemW = 0, m_colText = 0, m_colTextW = 0;
    int m_total = 0;
    int m_scroll = 0;
    bool m_drag = false;
    int m_dragOffset = 0;
};

BEGIN_MESSAGE_MAP(CThemeDialog, CDialog)
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_MOUSEWHEEL()
    ON_WM_LBUTTONDOWN()
    ON_WM_LBUTTONUP()
    ON_WM_MOUSEMOVE()
    ON_BN_CLICKED(IDYES, OnYes)
    ON_BN_CLICKED(IDNO, OnNo)
    ON_BN_CLICKED(IDC_TB_COPY, OnCopy)
END_MESSAGE_MAP()

INT_PTR CThemeDialog::Run(const CString& titleEn)
{
    const CString title = Lang::Tr(titleEn);
    // Empty dialog template: caption + system menu, no controls (everything is drawn / created in code).
    DLGTEMPLATE t = {};
    t.style = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME;
    const BYTE* p = reinterpret_cast<const BYTE*>(&t);
    m_tmpl.assign(p, p + sizeof(t));
    const WORD zero = 0;
    for (int i = 0; i < 2; ++i)   // no menu, default class
    {
        m_tmpl.push_back(static_cast<BYTE>(zero & 0xFF));
        m_tmpl.push_back(static_cast<BYTE>(zero >> 8));
    }
    for (int i = 0; i <= title.GetLength(); ++i)
    {
        const WORD ch = i < title.GetLength() ? title[i] : 0;
        m_tmpl.push_back(static_cast<BYTE>(ch & 0xFF));
        m_tmpl.push_back(static_cast<BYTE>(ch >> 8));
    }
    while (m_tmpl.size() % 4)
        m_tmpl.push_back(0);

    InitModalIndirect(reinterpret_cast<LPCDLGTEMPLATE>(m_tmpl.data()), m_parent);
    return DoModal();
}

BOOL CThemeDialog::OnInitDialog()
{
    CDialog::OnInitDialog();

    BOOL dark = TRUE;
    DwmSetWindowAttribute(m_hWnd, kDwmDarkMode, &dark, sizeof(dark));
    COLORREF caption = Theme::kBg, captionText = Theme::kText;
    DwmSetWindowAttribute(m_hWnd, kDwmCaptionColor, &caption, sizeof(caption));
    DwmSetWindowAttribute(m_hWnd, kDwmTextColor, &captionText, sizeof(captionText));

    m_pad = S(24);
    {
        CClientDC dc(this);
        if (m_table)
            LayoutTable(dc);
        else
            LayoutMessage(dc);
    }

    CRect outer(0, 0, m_cw, m_ch);
    AdjustWindowRectEx(&outer, GetStyle(), FALSE, GetExStyle());
    SetWindowPos(nullptr, 0, 0, outer.Width(), outer.Height(), SWP_NOMOVE | SWP_NOZORDER);
    CenterWindow(m_parent);

    if (m_table)
    {
        m_b1.Create(L"CLOSE", CFlatButton::Kind::Primary, this, IDOK);
        m_b2.Create(L"COPY", CFlatButton::Kind::Outline, this, IDC_TB_COPY);
    }
    else if (m_buttons == ThemeBox::Buttons::YesNo)
    {
        m_b1.Create(L"YES", CFlatButton::Kind::Primary, this, IDYES);
        m_b2.Create(L"NO", CFlatButton::Kind::Outline, this, IDNO);
    }
    else
        m_b1.Create(L"OK", CFlatButton::Kind::Primary, this, IDOK);
    PlaceButtons();

    m_b1.SetFocus();
    return FALSE;
}

void CThemeDialog::PlaceButtons()
{
    const int bw = S(116), bh = S(40), gap = S(10);
    const int top = m_ch - m_pad - bh;
    int right = m_cw - m_pad;
    m_b1.MoveWindow(right - bw, top, bw, bh);
    if (m_b2.GetSafeHwnd())
        m_b2.MoveWindow(right - bw - gap - bw, top, bw, bh);
}

// ---------------------------------------------------------------- message layout / paint

void CThemeDialog::LayoutMessage(CDC& dc)
{
    const int iconD = S(44);
    m_cw = S(500);
    m_iconRect = CRect(m_pad, m_pad, m_pad + iconD, m_pad + iconD);

    const int textLeft = m_iconRect.right + S(18);
    const int textW = m_cw - textLeft - m_pad;
    const int textH = WrapHeight(dc, m_text, textW, Theme::Font::Body);
    m_textRect = CRect(textLeft, m_pad, textLeft + textW, m_pad + (std::max)(textH, iconD));

    // Short one-line messages sit centred beside the icon.
    if (textH < iconD)
        m_textRect.top += (iconD - textH) / 2;

    const int contentBottom = (std::max)(static_cast<int>(m_iconRect.bottom), m_pad + textH);
    m_ch = contentBottom + S(28) + S(40) + m_pad;
}

void CThemeDialog::PaintMessage(CDC& dc)
{
    COLORREF fill = Theme::kOrangeBg, edge = Theme::kOrangeEdge, glyphColor = Theme::kOrange;
    const wchar_t* glyph = L"i";
    switch (m_icon)
    {
    case ThemeBox::Icon::Warning:  glyph = L"!"; break;
    case ThemeBox::Icon::Error:    glyph = L"!"; fill = Theme::kRedBg; edge = Theme::kRedEdge; glyphColor = Theme::kRed; break;
    case ThemeBox::Icon::Question: glyph = L"?"; break;
    default: break;
    }

    const CPoint c = m_iconRect.CenterPoint();
    const int r = m_iconRect.Width() / 2;
    Theme::Circle(dc, c.x, c.y, r, edge);
    Theme::Circle(dc, c.x, c.y, r - (std::max)(1, S(2)), fill);
    Theme::Text(dc, glyph, m_iconRect, Theme::Font::Title, glyphColor, Theme::kCenter);

    Theme::Text(dc, m_text, m_textRect, Theme::Font::Body, Theme::kText, kWrap);
}

// ---------------------------------------------------------------- table layout / paint

void CThemeDialog::LayoutTable(CDC& dc)
{
    RECT work = {};
    SystemParametersInfo(SPI_GETWORKAREA, 0, &work, 0);
    m_cw = (std::min)(S(920), static_cast<int>(work.right - work.left) - S(60));
    m_ch = (std::min)(S(640), static_cast<int>(work.bottom - work.top) - S(80));

    const CSize chip = Theme::Measure(dc, m_summary, Theme::Font::Button);
    m_chipRect = CRect(m_pad, m_pad, m_pad + chip.cx + S(36), m_pad + S(36));
    m_countsRect = CRect(m_chipRect.right + S(16), m_pad, m_cw - m_pad, m_pad + S(36));

    const int buttonsTop = m_ch - m_pad - S(40);
    m_tableRect = CRect(m_pad, m_chipRect.bottom + S(18), m_cw - m_pad, buttonsTop - S(16));
    m_headerH = S(38);

    m_colSev = m_tableRect.left + S(18);
    m_colSevW = S(92);
    m_colItem = m_colSev + m_colSevW + S(16);
    m_colItemW = S(190);
    m_colText = m_colItem + m_colItemW + S(16);
    m_colTextW = m_tableRect.right - S(30) - m_colText;

    m_bodyRect = CRect(m_tableRect.left + 1, m_tableRect.top + m_headerH, m_tableRect.right - 1, m_tableRect.bottom - S(6));

    m_total = 0;
    for (Row& r : m_rows)
    {
        const int h = (std::max)(WrapHeight(dc, r.where.IsEmpty() ? CString(L"System") : r.where, m_colItemW, Theme::Font::Body),
                                 WrapHeight(dc, r.text, m_colTextW, Theme::Font::Body));
        r.height = (std::max)(S(46), h + S(26));
        m_total += r.height;
    }
}

bool CThemeDialog::ThumbRect(CRect& out) const
{
    const int max = MaxScroll();
    if (max <= 0)
        return false;
    const int track = m_bodyRect.Height();
    const int thumbH = (std::max)(S(34), track * track / m_total);
    const int y = m_bodyRect.top + (track - thumbH) * m_scroll / max;
    out = CRect(m_tableRect.right - S(14), y, m_tableRect.right - S(10), y + thumbH);
    return true;
}

void CThemeDialog::SetScroll(int y)
{
    y = (std::max)(0, (std::min)(y, MaxScroll()));
    if (y != m_scroll)
    {
        m_scroll = y;
        InvalidateRect(m_tableRect, FALSE);
    }
}

void CThemeDialog::PaintTable(CDC& dc)
{
    using namespace Theme;

    // Verdict chip and counts
    RoundRect(dc, m_chipRect, S(10), m_verdictFill, m_verdictEdge, Sf(1.2f));
    Text(dc, m_summary, m_chipRect, Font::Button, m_verdictText, kCenter);
    Text(dc, m_counts, m_countsRect, Font::Small, kTextDim, kLeft);

    // Table frame and column headers
    RoundRect(dc, m_tableRect, S(12), kSurface, kBorder, Sf(1.0f));
    const int hy = m_tableRect.top;
    const CRect hdr(0, hy, 0, hy + m_headerH);
    Text(dc, L"SEVERITY", CRect(m_colSev, hdr.top, m_colSev + m_colSevW, hdr.bottom), Font::Caps, kTextFaint, kLeft);
    Text(dc, L"ITEM", CRect(m_colItem, hdr.top, m_colItem + m_colItemW, hdr.bottom), Font::Caps, kTextFaint, kLeft);
    Text(dc, L"FINDING", CRect(m_colText, hdr.top, m_colText + m_colTextW, hdr.bottom), Font::Caps, kTextFaint, kLeft);
    dc.FillSolidRect(m_tableRect.left + 1, hdr.bottom - 1, m_tableRect.Width() - 2, 1, kBorder);

    if (m_rows.empty())
    {
        const CRect r(m_bodyRect.left + S(24), m_bodyRect.top + S(18), m_bodyRect.right - S(24), m_bodyRect.bottom);
        Text(dc, L"Nothing flagged. This only covers what the tool can see: a spoofer that rewrites a value consistently "
                 L"at every level is invisible to it, which is what the saved baseline is for.",
             r, Font::Body, kTextDim, kWrap);
        return;
    }

    // Rows (clipped to the body so partly scrolled rows do not spill over the header / frame)
    const int saved = dc.SaveDC();
    dc.IntersectClipRect(m_bodyRect);
    int y = m_bodyRect.top - m_scroll;
    for (size_t i = 0; i < m_rows.size(); ++i)
    {
        const Row& row = m_rows[i];
        const int bottom = y + row.height;
        if (bottom > m_bodyRect.top && y < m_bodyRect.bottom)
        {
            COLORREF fill, edge, ink;
            SeverityColors(row.sev, fill, edge, ink);

            const CRect badge(m_colSev, y + S(12), m_colSev + m_colSevW, y + S(12) + S(24));
            RoundRect(dc, badge, S(8), fill, edge, Sf(1.0f));
            Text(dc, SeverityName(row.sev), badge, Font::Caps, ink, kCenter);

            Text(dc, row.where.IsEmpty() ? CString(L"System") : row.where,
                 CRect(m_colItem, y + S(13), m_colItem + m_colItemW, bottom), Font::Body, kTextDim, kWrap);
            Text(dc, row.text, CRect(m_colText, y + S(13), m_colText + m_colTextW, bottom), Font::Body, kText, kWrap);

            if (i + 1 < m_rows.size())
                dc.FillSolidRect(m_tableRect.left + S(14), bottom - 1, m_tableRect.Width() - S(28), 1, kBorder);
        }
        y = bottom;
    }
    dc.RestoreDC(saved);

    CRect thumb;
    if (ThumbRect(thumb))
        RoundRect(dc, thumb, S(2), m_drag ? kOrange : kFieldBorder);
}

void CThemeDialog::OnPaint()
{
    Theme::BufferedPaint bp(this);
    CDC& dc = bp.DC();
    dc.FillSolidRect(bp.Rect(), Theme::kBg);
    if (m_table)
        PaintTable(dc);
    else
        PaintMessage(dc);
}

// ---------------------------------------------------------------- input

BOOL CThemeDialog::OnMouseWheel(UINT, short delta, CPoint)
{
    if (m_table)
        SetScroll(m_scroll - delta * S(60) / WHEEL_DELTA);
    return TRUE;
}

void CThemeDialog::OnLButtonDown(UINT flags, CPoint pt)
{
    CRect thumb;
    if (m_table && ThumbRect(thumb))
    {
        CRect hit = thumb;
        hit.InflateRect(S(8), 0);
        if (hit.PtInRect(pt))
        {
            m_drag = true;
            m_dragOffset = pt.y - thumb.top;
            SetCapture();
            InvalidateRect(m_tableRect, FALSE);
            return;
        }
    }
    CDialog::OnLButtonDown(flags, pt);
}

void CThemeDialog::OnMouseMove(UINT flags, CPoint pt)
{
    CRect thumb;
    if (m_drag && ThumbRect(thumb))
    {
        const int travel = m_bodyRect.Height() - thumb.Height();
        if (travel > 0)
            SetScroll(MaxScroll() * (pt.y - m_dragOffset - m_bodyRect.top) / travel);
        return;
    }
    CDialog::OnMouseMove(flags, pt);
}

void CThemeDialog::OnLButtonUp(UINT flags, CPoint pt)
{
    if (m_drag)
    {
        m_drag = false;
        ReleaseCapture();
        InvalidateRect(m_tableRect, FALSE);
        return;
    }
    CDialog::OnLButtonUp(flags, pt);
}

void CThemeDialog::OnCopy()
{
    CString text = Lang::Tr(m_summary) + L"\r\n";
    for (const Row& r : m_rows)
        text += L"\r\n[" + Lang::Tr(SeverityName(r.sev)) + L"] " + Lang::Tr(r.where.IsEmpty() ? CString(L"System") : r.where) + L": " + Lang::Tr(r.text);

    if (OpenClipboard())
    {
        EmptyClipboard();
        const SIZE_T bytes = (text.GetLength() + 1) * sizeof(wchar_t);
        if (HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, bytes))
        {
            memcpy(GlobalLock(mem), text.GetString(), bytes);
            GlobalUnlock(mem);
            if (!SetClipboardData(CF_UNICODETEXT, mem))
                GlobalFree(mem);
        }
        CloseClipboard();
    }
    m_b2.SetWindowText(L"COPIED");
    m_b2.Invalidate(FALSE);
}

// ==================================================================== public

namespace ThemeBox
{
    INT_PTR Show(CWnd* parent, const CString& title, const CString& text, Icon icon, Buttons buttons)
    {
        CThemeDialog dlg(parent);
        dlg.m_text = text;
        dlg.m_icon = icon;
        dlg.m_buttons = buttons;
        return dlg.Run(title);
    }

    void ShowFindings(CWnd* parent, const Analysis& analysis, const std::vector<CardView>& cards)
    {
        CThemeDialog dlg(parent);
        dlg.m_table = true;
        dlg.m_summary = analysis.Summary();

        int high = 0, warn = 0, info = 0;
        for (Severity s : { Severity::High, Severity::Warning, Severity::Info })
            for (const Finding& f : analysis.findings)
            {
                if (f.severity != s)
                    continue;
                Row r;
                r.sev = s;
                r.text = f.text;
                if (!f.key.IsEmpty())
                    for (const CardView& c : cards)
                        if (c.key == f.key)
                            r.where = c.title;
                dlg.m_rows.push_back(std::move(r));
                (s == Severity::High ? high : (s == Severity::Warning ? warn : info))++;
            }
        CString hs, ws, ns, sep = L"   \x2022   ";
        hs.Format(L"%d high", high);
        ws.Format(warn == 1 ? L"%d warning" : L"%d warnings", warn);
        ns.Format(info == 1 ? L"%d note" : L"%d notes", info);
        dlg.m_counts = Lang::Tr(hs) + sep + Lang::Tr(ws) + sep + Lang::Tr(ns);

        switch (analysis.verdict)
        {
        case Verdict::NoSigns:
            dlg.m_verdictFill = Theme::kGreenBg; dlg.m_verdictEdge = Theme::kGreen; dlg.m_verdictText = Theme::kGreen; break;
        case Verdict::Likely:
            dlg.m_verdictFill = Theme::kRedBg; dlg.m_verdictEdge = Theme::kRedEdge; dlg.m_verdictText = Theme::kRed; break;
        case Verdict::Suspicious:
            dlg.m_verdictFill = Theme::kOrangeBg; dlg.m_verdictEdge = Theme::kOrangeEdge; dlg.m_verdictText = Theme::kOrange; break;
        default:
            dlg.m_verdictFill = Theme::kSurfaceHi; dlg.m_verdictEdge = Theme::kBorder; dlg.m_verdictText = Theme::kTextDim; break;
        }
        dlg.Run(L"Spoofing analysis");
    }
}
