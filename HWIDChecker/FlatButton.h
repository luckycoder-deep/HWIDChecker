#pragma once

#include <afxwin.h>
#include "Theme.h"

// Owner-drawn button matching the dark theme.
class CFlatButton : public CButton
{
public:
    enum class Kind
    {
        Primary,   // filled orange
        Outline,   // dark surface with border
        Ghost,     // text only, turns green on hover
        Link,      // small caps orange text (size the button to the text)
    };

    BOOL Create(LPCWSTR text, Kind kind, CWnd* parent, UINT id, COLORREF background = Theme::kBg);

protected:
    void DrawItem(LPDRAWITEMSTRUCT dis) override;

    afx_msg void OnMouseMove(UINT flags, CPoint pt);
    afx_msg void OnMouseLeave();
    afx_msg BOOL OnSetCursor(CWnd* wnd, UINT hitTest, UINT message);
    afx_msg BOOL OnEraseBkgnd(CDC*) { return TRUE; }

    DECLARE_MESSAGE_MAP()

private:
    Kind m_kind = Kind::Primary;
    COLORREF m_background = Theme::kBg;
    bool m_hover = false;
};
