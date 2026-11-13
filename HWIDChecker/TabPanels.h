#pragma once

#include <afxwin.h>
#include <vector>
#include "FlatButton.h"
#include "Lang.h"

// "Games" tab: empty state with an Add Game button (not wired up).
class CGamesPanel : public CWnd
{
public:
    BOOL Create(CWnd* parent, UINT id);
    void Relabel();   // after a language change

protected:
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC*) { return TRUE; }
    afx_msg void OnSize(UINT type, int cx, int cy);

    DECLARE_MESSAGE_MAP()

private:
    CFlatButton m_addGame;
};

// "Settings" tab: list of preference rows with toggle switches (visual state only).
class CSettingsPanel : public CWnd
{
public:
    BOOL Create(CWnd* parent, UINT id);

protected:
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC*) { return TRUE; }
    afx_msg void OnLButtonDown(UINT flags, CPoint pt);
    afx_msg void OnMouseMove(UINT flags, CPoint pt);
    afx_msg void OnCaptureChanged(CWnd* wnd);
    afx_msg BOOL OnSetCursor(CWnd* wnd, UINT hitTest, UINT message);

    DECLARE_MESSAGE_MAP()

private:
    struct Row
    {
        Str title;
        Str description;
        bool on;
    };

    CRect LanguageRect() const;      // the language card at the top
    CRect LanguageButton() const;    // dropdown button inside it
    CRect LanguageItem(int i) const; // entry of the open list (drawn over the rows below)
    int HitLanguage(CPoint pt) const;   // list entry under pt, or -1
    void CloseList();

    bool m_open = false;
    int m_hoverItem = -1;
    CRect RowRect(int i) const;
    int HitRow(CPoint pt) const;

    std::vector<Row> m_rows;
};
