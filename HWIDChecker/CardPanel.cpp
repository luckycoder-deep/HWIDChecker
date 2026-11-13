#include "CardPanel.h"
#include "Theme.h"
#include "Lang.h"

#include <algorithm>

using namespace Theme;

namespace
{
    constexpr int kCardH = 130;       // 96-DPI units
    constexpr int kGap = 10;
    constexpr int kGutter = 14;       // space on the right for the scroll thumb
    constexpr UINT kFirstEditId = 2000;
    constexpr int kRowH = 26;         // one line of the SOURCES dropdown
    constexpr int kDropPad = 14;      // padding above / below the dropdown rows
    constexpr int kFindH = 38;        // one finding in the dropdown (up to two lines of text)
}

BEGIN_MESSAGE_MAP(CCardPanel, CWnd)
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_SIZE()
    ON_WM_MOUSEWHEEL()
    ON_WM_LBUTTONDOWN()
    ON_WM_LBUTTONUP()
    ON_WM_MOUSEMOVE()
    ON_WM_CAPTURECHANGED()
    ON_CONTROL_RANGE(EN_CHANGE, kFirstEditId, 0xDFFF, OnEditChanged)
    ON_WM_SETCURSOR()
    ON_WM_CTLCOLOR()
END_MESSAGE_MAP()

BOOL CCardPanel::Create(CWnd* parent, UINT id)
{
    m_fieldBrush.CreateSolidBrush(kField);
    CString cls = AfxRegisterWndClass(0, ::LoadCursor(nullptr, IDC_ARROW));
    return CWnd::Create(cls, L"", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, CRect(0, 0, 0, 0), parent, id);
}

void CCardPanel::AddCard(const CardInfo& info)
{
    auto card = std::make_unique<Card>();
    card->info = info;
    card->checked = info.checked;

    const UINT id = kFirstEditId + static_cast<UINT>(m_cards.size()) * 2;
    card->original.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL | ES_READONLY, CRect(0, 0, 0, 0), this, id);
    // The CHANGED field is editable; typed text is mirrored into info.changed (see OnEditChanged).
    card->changed.Create(WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, CRect(0, 0, 0, 0), this, id + 1);

    for (CEdit* e : { &card->original, &card->changed })
    {
        e->SetFont(Theme::GetFont(Font::Mono));
        e->SetMargins(0, 0);
    }
    card->original.SetWindowText(info.original);
    card->changed.SetWindowText(info.changed);

    m_cards.push_back(std::move(card));
    PositionEdits();
    Invalidate(FALSE);
}

void CCardPanel::OnEditChanged(UINT id)
{
    const int idx = static_cast<int>(id) - static_cast<int>(kFirstEditId);
    if (idx < 0 || idx >= CardCount() * 2 || (idx % 2) == 0)
        return;
    m_cards[idx / 2]->changed.GetWindowText(m_cards[idx / 2]->info.changed);
}

void CCardPanel::Clear()
{
    m_cards.clear();   // destroys the edit controls
    m_scroll = 0;
    Invalidate(FALSE);
}

void CCardPanel::SetChanged(int index, const CString& value)
{
    if (index < 0 || index >= CardCount())
        return;
    m_cards[index]->info.changed = value;
    m_cards[index]->changed.SetWindowText(value);
    InvalidateRect(CardRect(index), FALSE);
}

int CCardPanel::CheckedCount() const
{
    return static_cast<int>(std::count_if(m_cards.begin(), m_cards.end(),
                                          [](const std::unique_ptr<Card>& c) { return c->checked; }));
}

void CCardPanel::SetAllChecked(bool checked)
{
    for (auto& c : m_cards)
        c->checked = checked;
    Invalidate(FALSE);
    if (CWnd* parent = GetParent())
        parent->SendMessage(WM_CARDS_SELECTION_CHANGED);
}

// ------------------------------------------------------------------ geometry

CRect CCardPanel::CardRect(int i) const
{
    CRect rc;
    GetClientRect(&rc);
    int top = -m_scroll;
    for (int j = 0; j < i; ++j)
        top += CardHeight(j) + S(kGap);
    return CRect(0, top, rc.right - S(kGutter), top + CardHeight(i));
}

// A card is S(kCardH) tall; an open SOURCES dropdown adds rows underneath.
int CCardPanel::CardHeight(int i) const
{
    const Card& c = *m_cards[i];
    return S(kCardH) + (c.expanded ? SourcesExtraHeight(c.info) : 0);
}

int CCardPanel::SourcesExtraHeight(const CardInfo& info) const
{
    int rows = 0;
    for (const SourceGroup& g : info.sources)
        rows += static_cast<int>(g.readings.size()) + (info.sources.size() > 1 ? 1 : 0);   // sub-header per group
    // Findings come first, two lines each; a gap separates them from the readings.
    const int findings = static_cast<int>(info.findings.size());
    return S(kDropPad) * 2 + rows * S(kRowH) + findings * S(kFindH) + (findings && rows ? S(8) : 0);
}

void CCardPanel::SetFindings(int index, const std::vector<CString>& findings, Severity flag)
{
    if (index < 0 || index >= CardCount())
        return;
    Card& c = *m_cards[index];
    c.info.findings = findings;
    c.info.flag = flag;
    if (c.expanded)
        PositionEdits();   // the card's height may have changed
    Invalidate(FALSE);
}

CRect CCardPanel::SourcesButtonRect(const CRect& card) const
{
    // Sits on the badge row, right of the CHANGEABLE badge.
    const int left = card.left + S(58) + S(114);
    return CRect(left, card.top + S(84), left + S(100), card.top + S(106));
}

CRect CCardPanel::FieldRect(const CRect& card, int which) const
{
    const int left = card.left + (std::max)(S(300), card.Width() * 44 / 100);
    const int top = card.top + S(30) + which * S(44);
    return CRect(left, top, card.right - S(24), top + S(36));
}

CRect CCardPanel::EditRect(const CRect& field, bool withIcon) const
{
    const int h = FontHeight(Font::Mono) + S(2);
    const int top = field.top + (field.Height() - h) / 2;
    const int right = field.right - S(14) - (withIcon ? S(26) : 0);
    return CRect(field.left + S(98), top, right, top + h);
}

CRect CCardPanel::ToggleRect(const CRect& card) const
{
    return CRect(card.left, card.top, FieldRect(card, 0).left - S(8), card.top + S(kCardH));
}

void CCardPanel::ToggleSources(int i)
{
    Card& c = *m_cards[i];
    c.expanded = !c.expanded;

    CRect rc;
    GetClientRect(&rc);
    m_scroll = std::clamp(m_scroll, 0, (std::max)(0, ContentHeight() - rc.Height()));
    if (c.expanded)
    {
        // Bring the freshly opened dropdown into view without pushing the card's own top off screen.
        const CRect card = CardRect(i);
        if (card.bottom > rc.bottom)
        {
            const int overflow = card.bottom - rc.bottom;
            const int room = (std::max)(0, static_cast<int>(card.top));   // keep the card's top on screen
            m_scroll = std::clamp(m_scroll + (std::min)(overflow, room), 0, (std::max)(0, ContentHeight() - rc.Height()));
        }
    }

    SetRedraw(FALSE);
    PositionEdits();
    SetRedraw(TRUE);
    RedrawWindow(nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
}

int CCardPanel::HitCard(CPoint pt) const
{
    for (int i = 0; i < CardCount(); ++i)
        if (CardRect(i).PtInRect(pt))
            return i;
    return -1;
}

CRect CCardPanel::CheckboxRect(const CRect& card) const
{
    const int top = card.top + S(kCardH) / 2 - S(11);   // centred on the card's top part, not the dropdown
    return CRect(card.left + S(20), top, card.left + S(42), top + S(22));
}

CRect CCardPanel::RefreshRect(const CRect& field) const
{
    return CRect(field.right - S(34), field.top + S(8), field.right - S(14), field.bottom - S(8));
}

int CCardPanel::ContentHeight() const
{
    int h = 0;
    for (int i = 0; i < CardCount(); ++i)
        h += CardHeight(i) + S(kGap);
    return (std::max)(0, h - S(kGap));
}

bool CCardPanel::ThumbRect(CRect& out) const
{
    CRect rc;
    GetClientRect(&rc);
    const int content = ContentHeight();
    const int view = rc.Height();
    if (view <= 0 || content <= view)
        return false;

    const int track = view - S(8);
    const int thumb = (std::max)(S(36), MulDiv(track, view, content));
    const int top = S(4) + MulDiv(track - thumb, m_scroll, content - view);
    out = CRect(rc.right - S(6), top, rc.right - S(2), top + thumb);
    return true;
}

// ------------------------------------------------------------------ scrolling

void CCardPanel::ScrollTo(int y)
{
    CRect rc;
    GetClientRect(&rc);
    y = std::clamp(y, 0, (std::max)(0, ContentHeight() - rc.Height()));
    if (y == m_scroll)
        return;

    m_scroll = y;
    SetRedraw(FALSE);
    PositionEdits();
    SetRedraw(TRUE);
    RedrawWindow(nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
}

void CCardPanel::PositionEdits()
{
    if (m_cards.empty())
        return;

    HDWP hdwp = BeginDeferWindowPos(CardCount() * 2);
    for (int i = 0; i < CardCount() && hdwp; ++i)
    {
        const CRect card = CardRect(i);
        Card& c = *m_cards[i];

        const CRect e0 = EditRect(FieldRect(card, 0), false);
        const CRect e1 = EditRect(FieldRect(card, 1), true);
        hdwp = DeferWindowPos(hdwp, c.original, nullptr, e0.left, e0.top, e0.Width(), e0.Height(), SWP_NOZORDER | SWP_NOACTIVATE);
        if (hdwp)
            hdwp = DeferWindowPos(hdwp, c.changed, nullptr, e1.left, e1.top, e1.Width(), e1.Height(), SWP_NOZORDER | SWP_NOACTIVATE);
    }
    if (hdwp)
        EndDeferWindowPos(hdwp);
}

void CCardPanel::OnSize(UINT type, int cx, int cy)
{
    CWnd::OnSize(type, cx, cy);
    m_scroll = std::clamp(m_scroll, 0, (std::max)(0, ContentHeight() - cy));
    PositionEdits();
    Invalidate(FALSE);
}

BOOL CCardPanel::OnMouseWheel(UINT, short delta, CPoint)
{
    ScrollTo(m_scroll - MulDiv(delta, S(90), WHEEL_DELTA));
    return TRUE;
}

// ------------------------------------------------------------------ painting

void CCardPanel::OnPaint()
{
    BufferedPaint bp(this);
    CDC& dc = bp.DC();
    const CRect& rc = bp.Rect();

    dc.FillSolidRect(rc, kBg);

    for (int i = 0; i < CardCount(); ++i)
    {
        const CRect card = CardRect(i);
        if (card.bottom >= 0 && card.top <= rc.bottom)
            DrawCard(dc, *m_cards[i], card);
    }

    CRect thumb;
    if (ThumbRect(thumb))
        RoundRect(dc, thumb, S(2), m_dragging ? kTextFaint : kBorder);
}

void CCardPanel::DrawCard(CDC& dc, const Card& c, const CRect& r)
{
    // Card body + left accent bar
    // A flagged card gets a coloured border: red for a strong sign of spoofing, orange for a warning.
    const COLORREF border = c.info.flag == Severity::High ? kRed
                          : c.info.flag == Severity::Warning ? kOrange
                          : (c.checked ? kOrangeEdge : kBorder);
    RoundRect(dc, r, S(14), kSurface, border);

    // Checkbox
    const CRect cb = CheckboxRect(r);
    if (c.checked)
    {
        RoundRect(dc, cb, S(6), kOrange);
        CheckGlyph(dc, cb, kOnAccent);
    }
    else
        RoundRect(dc, cb, S(6), kField, kFieldBorder, Sf(1.5f));

    // Title block
    const int tx = r.left + S(58);
    const int textRight = FieldRect(r, 0).left - S(16);
    Text(dc, c.info.title, CRect(tx, r.top + S(28), textRight, r.top + S(50)), Font::CardTitle, kText);
    Text(dc, c.info.subtitle, CRect(tx, r.top + S(52), textRight, r.top + S(70)), Font::Small, kTextDim);

    // Flag count (warnings and strong signs), right-aligned on the title row
    if (c.info.flag != Severity::Info)
    {
        int n = 0;
        for (const CString& f : c.info.findings)
            n += f.Left(4) != L"NOTE";
        CString label;
        label.Format(L"%d FLAG%s", n, n == 1 ? L"" : L"S");
        const bool high = c.info.flag == Severity::High;
        const CSize ts = Measure(dc, label, Font::Caps);
        const CRect pill(textRight - ts.cx - S(20), r.top + S(27), textRight, r.top + S(49));
        RoundRect(dc, pill, pill.Height() / 2, high ? kRedBg : kOrangeBg);
        Text(dc, label, pill, Font::Caps, high ? kRed : kOrange, kCenter);
    }

    // Badge (visual only)
    const CString badge = L"CHANGEABLE";
    const CSize sz = Measure(dc, badge, Font::Caps);
    const CRect b(tx, r.top + S(84), tx + sz.cx + S(18), r.top + S(106));
    RoundRect(dc, b, b.Height() / 2, kGreenBg);
    Text(dc, badge, b, Font::Caps, kGreen, kCenter);

    // ORIGINAL / CHANGED fields
    for (int which = 0; which < 2; ++which)
    {
        const CRect f = FieldRect(r, which);
        RoundRect(dc, f, S(10), kField, kFieldBorder);

        const CRect label(f.left + S(14), f.top, f.left + S(84), f.bottom);
        Text(dc, which ? L"CHANGED" : L"ORIGINAL", label, Font::Caps,
             which ? kOrange : kTextFaint);
        dc.FillSolidRect(f.left + S(88), f.top + S(9), (std::max)(1, S(1)), f.Height() - S(18), kFieldBorder);

        if (which == 1)
            RefreshGlyph(dc, RefreshRect(f), kTextDim);   // regenerate icon (visual only)
        else if (!c.info.origin.IsEmpty())
        {
            // The route that produced the ORIGINAL value, right above its label: green for the kernel
            // driver, orange when it fell back to a user-mode method.
            const bool kernel = c.info.origin.Left(6) == L"Kernel";
            Text(dc, c.info.origin, CRect(f.left + S(14), r.top + S(9), f.right - S(14), f.top - S(3)),
                 Font::Small, kernel ? kGreen : kOrange);
        }
    }

    if (HasDropdown(c.info))
    {
        // SOURCES button: status dot (red / orange = flagged, or a method disagrees with the kernel
        // value; green = all agree; grey = nothing to compare), label, chevron.
        int match = 0, mismatch = 0;
        for (const SourceGroup& g : c.info.sources)
            for (const SourceReading& x : g.readings)
            {
                const ReadingState s = ClassifyReading(g, x);
                match += s == ReadingState::Match;
                mismatch += s == ReadingState::Mismatch;
            }
        const COLORREF dotColor = c.info.flag == Severity::High ? kRed
                                : (mismatch || c.info.flag == Severity::Warning) ? kOrange
                                : (match ? kGreen : kTextFaint);

        const CRect sb = SourcesButtonRect(r);
        RoundRect(dc, sb, sb.Height() / 2, c.expanded ? kOrangeBg : kField, c.expanded ? kOrangeEdge : kFieldBorder);
        Circle(dc, sb.left + S(12), sb.CenterPoint().y, S(3), dotColor);
        Text(dc, L"SOURCES", CRect(sb.left + S(22), sb.top, sb.right - S(24), sb.bottom), Font::Caps,
             c.expanded ? kOrange : kTextDim);

        // Chevron: points down when closed, up when open.
        const COLORREF chevron = c.expanded ? kOrange : kTextDim;
        CPen pen(PS_SOLID, (std::max)(1, S(2)), chevron);
        CPen* oldPen = dc.SelectObject(&pen);
        const int cx = sb.right - S(14), cy = sb.CenterPoint().y;
        const int dy = c.expanded ? S(2) : -S(2);
        dc.MoveTo(cx - S(4), cy + dy);
        dc.LineTo(cx, cy - dy);
        dc.LineTo(cx + S(4), cy + dy);
        dc.SelectObject(oldPen);

        if (c.expanded)
            DrawSources(dc, c, r);
    }
}

// The dropdown: one line per method with a status dot, its name, and the value it returned.
// Orange = differs from the kernel value, green = same, grey = returned nothing (reason shown).
void CCardPanel::DrawSources(CDC& dc, const Card& c, const CRect& r)
{
    const int divY = r.top + S(kCardH) - S(2);
    dc.FillSolidRect(r.left + S(20), divY, r.Width() - S(40), (std::max)(1, S(1)), kBorder);

    const int tx = r.left + S(58);
    const int methodW = (std::min)(S(340), r.Width() * 2 / 5);
    const bool multi = c.info.sources.size() > 1;

    int y = r.top + S(kCardH) + S(kDropPad) - S(2);

    // Findings first: why this value looks spoofed (red = strong sign, orange = warning, grey = note).
    for (const CString& f : c.info.findings)
    {
        const CString tag = f.Left(4);
        const COLORREF color = tag == L"HIGH" ? kRed : (tag == L"WARN" ? kOrange : kTextDim);
        Circle(dc, tx + S(4), y + S(11), S(4), color);
        const CRect fr(tx + S(18), y, r.right - S(24), y + S(kFindH));
        CRect textRect = fr;
        dc.SelectObject(Theme::GetFont(Font::Small));
        dc.SetBkMode(TRANSPARENT);
        dc.SetTextColor(color == kTextDim ? kTextDim : kText);
        dc.DrawText(Lang::Tr(f.Mid(6)), textRect, DT_LEFT | DT_WORDBREAK | DT_END_ELLIPSIS | DT_NOPREFIX);
        y += S(kFindH);
    }
    if (!c.info.findings.empty() && !c.info.sources.empty())
    {
        dc.FillSolidRect(tx, y + S(2), r.right - S(24) - tx, (std::max)(1, S(1)), kBorder);
        y += S(8);
    }

    for (const SourceGroup& g : c.info.sources)
    {
        if (multi)
        {
            // Sub-header with the kernel's value for this group (e.g. current vs permanent MAC).
            Text(dc, g.title, CRect(tx, y, tx + methodW, y + S(kRowH)), Font::Caps, kTextFaint);
            CString ref = g.reference.IsEmpty() ? CString(L"kernel: n/a") : L"kernel: " + g.reference;
            Text(dc, ref, CRect(tx + methodW + S(12), y, r.right - S(24), y + S(kRowH)), Font::MonoSmall, kTextDim);
            y += S(kRowH);
        }

        for (const SourceReading& x : g.readings)
        {
            const ReadingState state = ClassifyReading(g, x);
            COLORREF dot = kTextFaint, valueColor = kText;
            switch (state)
            {
            case ReadingState::Match:     dot = kGreen; break;
            case ReadingState::Mismatch:  dot = kOrange; valueColor = kOrange; break;
            case ReadingState::Unchecked: dot = kTextDim; break;
            case ReadingState::Empty:     break;
            }

            Circle(dc, tx + S(4), y + S(kRowH) / 2, S(4), dot);
            Text(dc, x.method, CRect(tx + S(18), y, tx + methodW, y + S(kRowH)), Font::Small, kTextDim);

            const CRect vr(tx + methodW + S(12), y, r.right - S(24), y + S(kRowH));
            if (state == ReadingState::Empty)
                Text(dc, x.note, vr, Font::Small, kTextFaint);
            else
                Text(dc, x.value, vr, Font::MonoSmall, valueColor);
            y += S(kRowH);
        }
    }
}

// ------------------------------------------------------------------ mouse
// Clicking the left part of a card toggles its checkbox. The regenerate icon is deliberately
// not interactive.

void CCardPanel::OnLButtonDown(UINT flags, CPoint pt)
{
    SetFocus();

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

    const int i = HitCard(pt);
    if (i >= 0)
    {
        const CRect card = CardRect(i);
        if (HasDropdown(m_cards[i]->info) && SourcesButtonRect(card).PtInRect(pt))
        {
            ToggleSources(i);
            return;
        }
        if (ToggleRect(card).PtInRect(pt))
        {
            m_cards[i]->checked = !m_cards[i]->checked;
            InvalidateRect(card, FALSE);
            if (CWnd* parent = GetParent())
                parent->SendMessage(WM_CARDS_SELECTION_CHANGED);
        }
        else if (RefreshRect(FieldRect(card, 1)).PtInRect(pt))
        {
            if (CWnd* parent = GetParent())
                parent->SendMessage(WM_CARD_REGENERATE, static_cast<WPARAM>(i));
        }
    }
    CWnd::OnLButtonDown(flags, pt);
}

BOOL CCardPanel::OnSetCursor(CWnd* wnd, UINT hitTest, UINT message)
{
    if (wnd == this && hitTest == HTCLIENT)
    {
        CPoint pt;
        GetCursorPos(&pt);
        ScreenToClient(&pt);

        const int i = HitCard(pt);
        if (i >= 0 && (ToggleRect(CardRect(i)).PtInRect(pt) ||
                       RefreshRect(FieldRect(CardRect(i), 1)).PtInRect(pt) ||
                       (HasDropdown(m_cards[i]->info) && SourcesButtonRect(CardRect(i)).PtInRect(pt))))
        {
            ::SetCursor(::LoadCursor(nullptr, IDC_HAND));
            return TRUE;
        }
    }
    return CWnd::OnSetCursor(wnd, hitTest, message);
}

void CCardPanel::OnMouseMove(UINT flags, CPoint pt)
{
    if (m_dragging)
    {
        CRect rc, thumb;
        GetClientRect(&rc);
        if (ThumbRect(thumb))
        {
            const int range = rc.Height() - S(8) - thumb.Height();
            const int maxScroll = ContentHeight() - rc.Height();
            if (range > 0)
                ScrollTo(m_dragStartScroll + MulDiv(pt.y - m_dragStartY, maxScroll, range));
        }
    }
    CWnd::OnMouseMove(flags, pt);
}

void CCardPanel::OnLButtonUp(UINT flags, CPoint pt)
{
    if (m_dragging)
        ReleaseCapture();
    CWnd::OnLButtonUp(flags, pt);
}

void CCardPanel::OnCaptureChanged(CWnd* wnd)
{
    if (m_dragging)
    {
        m_dragging = false;
        Invalidate(FALSE);
    }
    CWnd::OnCaptureChanged(wnd);
}

HBRUSH CCardPanel::OnCtlColor(CDC* dc, CWnd* wnd, UINT ctlColor)
{
    const int idx = static_cast<int>(wnd->GetDlgCtrlID()) - static_cast<int>(kFirstEditId);
    if (idx >= 0 && idx < CardCount() * 2)
    {
        const bool isChanged = (idx % 2) == 1;
        dc->SetTextColor(isChanged ? kGreen : kTextDim);
        dc->SetBkColor(kField);
        return m_fieldBrush;
    }
    return CWnd::OnCtlColor(dc, wnd, ctlColor);
}
