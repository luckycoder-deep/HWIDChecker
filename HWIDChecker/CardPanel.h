#pragma once

#include <afxwin.h>
#include <memory>
#include <vector>
#include "HwidCollector.h"
#include "HwidSources.h"
#include "HwidAnalysis.h"

struct CardInfo
{
    CString title;
    CString subtitle;
    CString original;   // value read by the driver
    CString changed;    // filled by the dialog after a (declared, not yet implemented) generate call
    ValueKind kind = ValueKind::Serial;   // selects which Generate* function applies
    CString origin;                       // how `original` was read (shown at the bottom of the card)
    std::vector<CString> findings;        // spoofing signs for this value, each prefixed "HIGH  " / "WARN  " / "NOTE  "
    bool checked = true;                  // selection state, kept across section switches
    Severity flag = Severity::Info;       // worst finding (Info = nothing to flag)
    std::vector<SourceGroup> sources;     // other ways of reading this value (SOURCES dropdown)
};

// Sent to the parent when a card's regenerate icon is clicked. WPARAM = card index.
constexpr UINT WM_CARD_REGENERATE = WM_APP + 2;

// Scrollable list of identifier cards. Each card has a checkbox, a title block,
// a badge and two value fields: ORIGINAL and CHANGED.
//
// Each card with source readings has a SOURCES button that opens a dropdown below the card listing
// every other method that reads the same value, compared against the value in ORIGINAL.
//
// Only the original value is ever filled in. The CHANGED field, the badge and the regenerate icon
// are visual elements only. The checkboxes just record a selection (click, SetAllChecked); nothing
// acts on that selection yet.
//
// Sent to the parent window whenever the selection changes.
constexpr UINT WM_CARDS_SELECTION_CHANGED = WM_APP + 1;

class CCardPanel : public CWnd
{
public:
    BOOL Create(CWnd* parent, UINT id);
    void AddCard(const CardInfo& info);
    void Clear();
    int CardCount() const { return static_cast<int>(m_cards.size()); }

    void SetAllChecked(bool checked);
    int CheckedCount() const;
    bool AllChecked() const { return CardCount() > 0 && CheckedCount() == CardCount(); }

    const CardInfo& GetInfo(int index) const { return m_cards[index]->info; }
    bool IsChecked(int index) const { return m_cards[index]->checked; }
    void SetChanged(int index, const CString& value);   // writes the CHANGED field
    void SetFindings(int index, const std::vector<CString>& findings, Severity flag);

protected:
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC*) { return TRUE; }
    afx_msg void OnSize(UINT type, int cx, int cy);
    afx_msg BOOL OnMouseWheel(UINT flags, short delta, CPoint pt);
    afx_msg void OnLButtonDown(UINT flags, CPoint pt);
    afx_msg void OnLButtonUp(UINT flags, CPoint pt);
    afx_msg void OnMouseMove(UINT flags, CPoint pt);
    afx_msg void OnCaptureChanged(CWnd* wnd);
    afx_msg void OnEditChanged(UINT id);
    afx_msg BOOL OnSetCursor(CWnd* wnd, UINT hitTest, UINT message);
    afx_msg HBRUSH OnCtlColor(CDC* dc, CWnd* wnd, UINT ctlColor);

    DECLARE_MESSAGE_MAP()

private:
    struct Card
    {
        CardInfo info;
        bool checked = true;
        bool expanded = false;   // SOURCES dropdown open
        CEdit original;
        CEdit changed;
    };

    CRect CardRect(int i) const;
    CRect FieldRect(const CRect& card, int which) const;
    CRect EditRect(const CRect& field, bool withIcon) const;
    CRect ToggleRect(const CRect& card) const;
    CRect CheckboxRect(const CRect& card) const;
    CRect RefreshRect(const CRect& field) const;
    CRect SourcesButtonRect(const CRect& card) const;
    static bool HasDropdown(const CardInfo& info) { return !info.sources.empty() || !info.findings.empty(); }
    int SourcesExtraHeight(const CardInfo& info) const;   // height of the open dropdown
    int CardHeight(int i) const;
    void ToggleSources(int i);
    void DrawSources(CDC& dc, const Card& card, const CRect& r);
    bool ThumbRect(CRect& out) const;
    int ContentHeight() const;
    int HitCard(CPoint pt) const;

    void ScrollTo(int y);
    void PositionEdits();
    void DrawCard(CDC& dc, const Card& card, const CRect& r);

    std::vector<std::unique_ptr<Card>> m_cards;
    CBrush m_fieldBrush;
    int m_scroll = 0;
    bool m_dragging = false;
    int m_dragStartY = 0;
    int m_dragStartScroll = 0;
};
