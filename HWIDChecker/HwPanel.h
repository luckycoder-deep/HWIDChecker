#pragma once

#include <afxwin.h>
#include <utility>
#include <vector>
#include "HwInfo.h"

// Sent to the parent when another menu item is picked. WPARAM = 0 for "All", else category index + 1.
constexpr UINT WM_HW_SECTION_CHANGED = WM_APP + 3;

// The "Hardware Sections" menu (left side of the identifiers view).
class CHwPanel : public CWnd
{
public:
    BOOL Create(CWnd* parent, UINT id);
    int Selected() const { return m_sel; }
    // Selected / total card count per menu item (index 0 = All, then category index + 1).
    void SetCounts(const std::vector<std::pair<int, int>>& counts) { m_counts = counts; if (GetSafeHwnd()) Invalidate(FALSE); }

protected:
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC*) { return TRUE; }
    afx_msg void OnSize(UINT type, int cx, int cy);
    afx_msg BOOL OnMouseWheel(UINT flags, short delta, CPoint pt);
    afx_msg void OnLButtonDown(UINT flags, CPoint pt);
    afx_msg void OnLButtonUp(UINT flags, CPoint pt);
    afx_msg void OnCaptureChanged(CWnd* wnd);
    afx_msg void OnMouseMove(UINT flags, CPoint pt);
    afx_msg void OnMouseLeave();
    afx_msg BOOL OnSetCursor(CWnd* wnd, UINT hitTest, UINT message);

    DECLARE_MESSAGE_MAP()

private:
    int ItemCount() const { return HwCategoryCount() + 1; }   // + "All"
    CRect ItemRect(int i) const;
    int HitItem(CPoint pt) const;
    void Select(int item);
    void ClampScroll();
    int ContentHeight() const;
    bool ThumbRect(CRect& out) const;

    std::vector<std::pair<int, int>> m_counts;
    bool m_dragging = false;
    int m_dragStartY = 0;
    int m_dragStartScroll = 0;
    int m_sel = 0;
    int m_hover = -1;
    int m_scroll = 0;
    bool m_tracking = false;
};
