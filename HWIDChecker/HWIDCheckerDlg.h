#pragma once

#include <afxdialogex.h>
#include <utility>
#include <vector>
#include "resource.h"
#include "CardPanel.h"
#include "FlatButton.h"
#include "TabPanels.h"
#include "HwPanel.h"
#include "HwInfo.h"
#include "DriverClient.h"
#include "HwidAnalysis.h"
#include "HwidCollector.h"
#include "HwidSources.h"
#include <atomic>
#include <thread>

// Everything the background read produces; applied to the UI on the main thread.
struct LoadResult
{
    bool driverOk = false;
    CString error;
    CString now;
    std::vector<HwidEntry> entries, secondRead;
    std::vector<Identifier> identifiers;
    std::vector<SourceGroup> groups;
    std::vector<HwExtraId> extras;   // spoofable values found while reading the hardware categories
    std::vector<CString> ethernetNames;
};

class CHWIDCheckerDlg : public CDialogEx
{
public:
    explicit CHWIDCheckerDlg(CWnd* parent = nullptr);
    ~CHWIDCheckerDlg() override;

    enum { IDD = IDD_HWIDCHECKER_DIALOG };

protected:
    BOOL OnInitDialog() override;
    void OnOK() override {}       // Enter does not close the window
    void OnCancel() override {}   // Esc does not close the window

    afx_msg void OnClose();
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC*) { return TRUE; }
    afx_msg void OnSize(UINT type, int cx, int cy);
    afx_msg void OnGetMinMaxInfo(MINMAXINFO* info);
    afx_msg void OnLButtonDown(UINT flags, CPoint pt);
    afx_msg void OnMouseMove(UINT flags, CPoint pt);
    afx_msg void OnMouseLeave();
    afx_msg void OnLButtonUp(UINT flags, CPoint pt);
    afx_msg void OnCaptureChanged(CWnd* wnd);
    afx_msg BOOL OnSetCursor(CWnd* wnd, UINT hitTest, UINT message);
    afx_msg BOOL OnMouseWheel(UINT flags, short delta, CPoint pt);
    afx_msg void OnRefresh();
    afx_msg void OnTimer(UINT_PTR id);
    afx_msg LRESULT OnLoadDone(WPARAM, LPARAM);
    afx_msg void OnSaveBaseline();   // SAVE BASELINE: remember the current values for later comparison

    // Select all / deselect all only changes the checkbox state of the cards.
    afx_msg void OnToggleSelectAll();
    afx_msg LRESULT OnSelectionChanged(WPARAM, LPARAM);

    // Declared and wired to the message map; bodies in the .cpp are intentionally empty.
    afx_msg void OnApply();
    afx_msg void OnRestore();     // RESTORE ORIGINAL
    afx_msg void OnRegenerate();  // REGENERATE all cards (OnRefresh above is REFRESH)
    afx_msg LRESULT OnRegenerateCard(WPARAM index, LPARAM);   // per-card regenerate icon
    afx_msg LRESULT OnLanguageChanged(WPARAM, LPARAM);        // from the settings panel

    DECLARE_MESSAGE_MAP()

private:
    enum Tab { TabAll, TabGames, TabSettings, TabCount };

    void Layout(int cx, int cy);
    void ApplyLanguage();                   // re-labels every control after a language change
    void SelectTab(int tab);
    void StartLoad();                       // reads on a worker thread while the spinner runs
    void CollectData(LoadResult& r);        // worker thread: no UI access
    void ApplyData(LoadResult& r);          // UI thread
    void SetLoading(bool loading);
    CRect ContentRect() const;
    void RunAnalysis();
    void ShowFindings();
    std::vector<CardView> BuildViews() const;
    COLORREF VerdictColor() const;
    void UpdateSelectionLink();
    void SyncChecked();           // copies the ticks of the visible cards into m_all
    int CheckedTotal() const;     // ticked cards over every section
    // Log scrolling
    int LogViewHeight() const;
    int LogContentHeight() const;
    void ClampLogScroll();
    bool LogThumbRect(CRect& out) const;
    void ShowSection(int item);   // fills m_cards with the cards of one menu item (0 = All)
    afx_msg LRESULT OnSectionChanged(WPARAM item, LPARAM) { ShowSection(static_cast<int>(item)); return 0; }
    CRect TabRect(int i) const;
    int HitTab(CPoint pt) const;

    HICON m_icon = nullptr;
    HICON m_headerIcon = nullptr;

    int m_volumeCount = 0;
    int m_adapterCount = 0;
    int m_diskCount = 0;

    bool m_loading = false;
    int m_spinStep = 0;
    std::thread m_worker;
    LoadResult m_result;

    int m_tab = TabAll;
    std::atomic<int> m_hwDone{ 0 };   // hardware categories read so far (worker writes, UI reads)
    int m_hoverTab = -1;
    bool m_trackingMouse = false;

    CDriverClient m_driver;
    bool m_driverOk = false;

    std::vector<HwidEntry> m_kernelA, m_kernelB;   // two successive kernel reads
    Analysis m_analysis;

    CHwPanel m_hw;
    std::vector<CardInfo> m_all;   // every card; m_cards shows the ones of the selected menu item
    std::vector<size_t> m_shown;   // index in m_all of each card currently in m_cards
    std::vector<int> m_allCat;    // category index (0-based) of each card in m_all
    CCardPanel m_cards;    CGamesPanel m_games;
    CSettingsPanel m_settings;

    CFlatButton m_lnkDeselect;
    CFlatButton m_lnkRegenerate;
    CFlatButton m_btnApply;
    CFlatButton m_btnRestore;
    CFlatButton m_btnRefresh;
    CFlatButton m_btnBaseline;

    // Layout rectangles (client coordinates)
    CRect m_rcTabs;
    CRect m_rcSection;
    CRect m_rcLog;
    CRect m_rcStatus;
    CRect m_rcVerdict;   // clickable verdict chip next to the section label

    std::vector<std::pair<CString, CString>> m_log;   // time, message
    int m_logScroll = 0;
    bool m_logDragging = false;
    int m_logDragStartY = 0, m_logDragStartScroll = 0;
};
