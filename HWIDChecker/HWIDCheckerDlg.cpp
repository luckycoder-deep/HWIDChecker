#include "HWIDChecker.h"
#include "HWIDCheckerDlg.h"
#include "HwidCollector.h"
#include "Lang.h"
#include "Theme.h"
#include "ThemeBox.h"

#include <algorithm>
#include <cmath>
#include <dwmapi.h>

#pragma comment(lib, "dwmapi.lib")

using namespace Theme;

static int CategoryOfCard(const CString& title);

namespace
{
    const wchar_t* TabName(int i)
    {
        static const Str ids[] = { Str::TabAll, Str::TabGames, Str::TabSettings };
        return L10n(ids[i]);
    }
    const wchar_t* SectionName(int i)
    {
        static const Str ids[] = { Str::SecIdentifiers, Str::SecGames, Str::SecPreferences };
        return L10n(ids[i]);
    }

    // DWM attributes (declared by newer SDKs only).
    constexpr DWORD kDwmDarkMode = 20;      // DWMWA_USE_IMMERSIVE_DARK_MODE
    constexpr DWORD kDwmCaptionColor = 35;  // DWMWA_CAPTION_COLOR (Windows 11)
    constexpr DWORD kDwmTextColor = 36;     // DWMWA_TEXT_COLOR (Windows 11)
}

CHWIDCheckerDlg::CHWIDCheckerDlg(CWnd* parent)
    : CDialogEx(IDD_HWIDCHECKER_DIALOG, parent)
{
    Lang::Init();
    m_icon = AfxGetApp()->LoadIcon(IDR_MAINFRAME);
}

CHWIDCheckerDlg::~CHWIDCheckerDlg()
{
    if (m_worker.joinable())
        m_worker.join();
    if (m_headerIcon)
        DestroyIcon(m_headerIcon);
}

BEGIN_MESSAGE_MAP(CHWIDCheckerDlg, CDialogEx)
    ON_WM_CLOSE()
    ON_WM_TIMER()
    ON_MESSAGE(WM_APP + 10, OnLoadDone)
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_SIZE()
    ON_WM_GETMINMAXINFO()
    ON_WM_LBUTTONDOWN()
    ON_WM_MOUSEMOVE()
    ON_WM_MOUSELEAVE()
    ON_WM_LBUTTONUP()
    ON_WM_CAPTURECHANGED()
    ON_WM_SETCURSOR()
    ON_WM_MOUSEWHEEL()
    ON_BN_CLICKED(IDC_BTN_REFRESH, OnRefresh)
    ON_BN_CLICKED(IDC_BTN_BASELINE, OnSaveBaseline)
    ON_BN_CLICKED(IDC_BTN_APPLY, OnApply)
    ON_BN_CLICKED(IDC_BTN_RESTORE, OnRestore)
    ON_BN_CLICKED(IDC_LNK_REGENERATE, OnRegenerate)
    ON_BN_CLICKED(IDC_LNK_DESELECT, OnToggleSelectAll)
    ON_MESSAGE(WM_CARDS_SELECTION_CHANGED, OnSelectionChanged)
    ON_MESSAGE(WM_CARD_REGENERATE, OnRegenerateCard)
    ON_MESSAGE(WM_HW_SECTION_CHANGED, OnSectionChanged)
    ON_MESSAGE(WM_LANGUAGE_CHANGED, OnLanguageChanged)
END_MESSAGE_MAP()

BOOL CHWIDCheckerDlg::OnInitDialog()
{
    CDialogEx::OnInitDialog();

    SetIcon(m_icon, TRUE);
    SetIcon(m_icon, FALSE);
    m_headerIcon = static_cast<HICON>(::LoadImage(AfxGetResourceHandle(), MAKEINTRESOURCE(IDR_MAINFRAME),
                                                  IMAGE_ICON, S(48), S(48), LR_DEFAULTCOLOR));

    // Dark title bar that blends with the client area.
    BOOL dark = TRUE;
    DwmSetWindowAttribute(m_hWnd, kDwmDarkMode, &dark, sizeof(dark));
    COLORREF caption = kBg, captionText = kText;
    DwmSetWindowAttribute(m_hWnd, kDwmCaptionColor, &caption, sizeof(caption));
    DwmSetWindowAttribute(m_hWnd, kDwmTextColor, &captionText, sizeof(captionText));

    // Panels for the three tabs
    m_hw.Create(this, IDC_HW_PANEL);
    m_cards.Create(this, IDC_CARD_PANEL);
    m_games.Create(this, IDC_GAMES_PANEL);
    m_settings.Create(this, IDC_SETTINGS_PANEL);
    // UI-only buttons (handlers are empty by design, see the header)
    m_lnkDeselect.Create(L10n(Str::DeselectAll), CFlatButton::Kind::Outline, this, IDC_LNK_DESELECT);
    m_lnkRegenerate.Create(L10n(Str::Regenerate), CFlatButton::Kind::Outline, this, IDC_LNK_REGENERATE);
    m_btnApply.Create(L10n(Str::ApplySelected), CFlatButton::Kind::Primary, this, IDC_BTN_APPLY);
    m_btnRestore.Create(L10n(Str::RestoreOriginal), CFlatButton::Kind::Outline, this, IDC_BTN_RESTORE);
    m_btnBaseline.Create(L10n(Str::SaveBaseline), CFlatButton::Kind::Outline, this, IDC_BTN_BASELINE);
    m_btnRefresh.Create(L10n(Str::Refresh), CFlatButton::Kind::Outline, this, IDC_BTN_REFRESH);

    // 1200 x 800 window (scaled for DPI), centered.
    SetWindowPos(nullptr, 0, 0, S(1200), S(800), SWP_NOMOVE | SWP_NOZORDER);
    CenterWindow();

    SelectTab(TabAll);
    StartLoad();   // the window is shown first, then the values are read behind a spinner
    return TRUE;
}

// Worker thread: only reads hardware data, never touches the UI.
void CHWIDCheckerDlg::CollectData(LoadResult& r)
{
    const HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    r.now = CTime::GetCurrentTime().Format(L"%H:%M:%S");

    // Detailed hardware sections for the Hardware tab; the spinner shows how many categories are done.
    m_hwDone = 0;
    {
        const std::vector<HwCategory> hw = CollectHardware([this](int done, int) { m_hwDone = done; });
        r.extras = HwExtraIdentifiers(hw);
        r.ethernetNames = HwEthernetNames(hw);
    }

    // Primary source: the kernel driver. If it cannot be loaded (not signed / test signing off,
    // file missing, ...) the cards fall back to the user-mode readers and the status says so.
    CString error;
    r.driverOk = m_driver.Open(error) && m_driver.Query(r.entries, error) && !r.entries.empty();

    // A second, identical query: a value that changes between two reads is being generated, not read.
    if (r.driverOk)
    {
        CString ignored;
        m_driver.Query(r.secondRead, ignored);
    }

    if (r.driverOk)
    {
        r.identifiers = IdentifiersFromDriver(r.entries);
        AddMissingVolumes(r.identifiers);   // drives the driver did not report are read in user mode
    }
    else
    {
        r.entries.clear();
        r.identifiers = RefreshIdentifiers();
        r.error = error;
    }

    // Every identifier again through the other routes (WMI, Win32, registry, SMBIOS, device IOCTLs),
    // compared against the driver's value on the Sources tab.
    r.groups = CollectSourceGroups(r.entries);

    // Adapters / disks the driver did not report are added from the user-mode readings.
    if (r.driverOk)
    {
        const bool sawAdapters = std::any_of(r.entries.begin(), r.entries.end(),
                                             [](const HwidEntry& e) { return e.category == L"Network"; });
        AddMissingFromSources(r.identifiers, r.groups, sawAdapters);
    }

    if (SUCCEEDED(hr))
        CoUninitialize();
}

// UI thread: display only, nothing is modified or written back.
void CHWIDCheckerDlg::ApplyData(LoadResult& r)
{
    m_all.clear();
    m_allCat.clear();
    m_shown.clear();
    m_cards.Clear();
    m_log.clear();
    m_volumeCount = m_adapterCount = m_diskCount = 0;
    m_driverOk = r.driverOk;
    const CString now = r.now;
    const std::vector<SourceGroup>& groups = r.groups;

    if (!m_driverOk)
        m_log.push_back({ now, L"Kernel driver unavailable, showing user-mode values: " + (r.error.IsEmpty() ? CString(L"no data") : r.error) });

    // Only Ethernet MACs are listed (if no card matches an Ethernet adapter name, all are kept).
    auto isEthernet = [&](const Identifier& id)
    {
        const int sep = id.subtitle.Find(L"  \x2022  ");
        const CString name = sep >= 0 ? id.subtitle.Left(sep) : id.subtitle;
        for (const CString& n : r.ethernetNames)
            if (!n.IsEmpty() && (name.CompareNoCase(n) == 0 || id.subtitle.Find(n) >= 0))
                return true;
        return false;
    };
    bool anyEthernet = false;
    for (const Identifier& id : r.identifiers)
        if (id.title == L"MAC Address" && isEthernet(id))
            anyEthernet = true;

    for (const Identifier& id : r.identifiers)
    {
        if (id.title.Left(14) == L"Physical Disk ")                                  // disks: volumes only
            continue;
        if (id.title == L"MAC Address" && anyEthernet && !isEthernet(id))
            continue;
        CardInfo card{ id.title, id.subtitle, id.value, CString(), id.kind };   // CHANGED stays empty until generated
        card.origin = id.origin;
        const CString key = SourceKeyForCard(id.title, id.subtitle);
        for (const SourceGroup& g : groups)
            if (g.key == key)
                card.sources.push_back(g);

        // The kernel driver is the first choice. Where it gave nothing for this value, fall back to
        // the lowest-level user-mode method that did answer, and say which one it was.
        const bool fromKernel = m_driverOk && id.origin.Left(6) == L"Kernel" && !id.value.IsEmpty() && id.value[0] != L'(';
        if (!fromKernel)
        {
            CString value, method;
            if (PickLowestLevelReading(card.sources, id.title, value, method))
            {
                card.original = value;
                card.origin = L"User mode  \x2022  " + method;
            }
        }
        m_all.push_back(card);
        m_allCat.push_back(CategoryOfCard(id.title));

        if (id.title == L"Volume Serial Number")
            ++m_volumeCount;
        else if (id.title == L"MAC Address")
            ++m_adapterCount;
        else if (id.title.Left(14) == L"Physical Disk ")
            ++m_diskCount;
    }

    auto plural = [](int n, LPCWSTR one, LPCWSTR many) { CString s; s.Format(L"%d %s", n, n == 1 ? one : many); return s; };
    CString loaded;
    loaded.Format(L"%s %d values: ", m_driverOk ? L"Kernel driver read" : L"Read", static_cast<int>(m_all.size()));
    m_log.push_back({ now, loaded + plural(m_volumeCount, L"volume", L"volumes") + L", " +
                           plural(m_adapterCount, L"network adapter", L"network adapters") + L", " +
                           plural(m_diskCount, L"disk", L"disks") });

    // Spoofable values found while reading the other hardware categories (serials, PNP ids, EDID, ARP ...).
    for (const HwExtraId& e : r.extras)
    {
        CardInfo card{ e.title, e.subtitle, e.value, CString(), e.kind };
        card.origin = e.origin;
        m_all.push_back(card);
        m_allCat.push_back(e.category);
    }

    // Look for signs of spoofing in everything that was read.
    m_kernelA = r.entries;
    m_kernelB = r.secondRead;
    RunAnalysis();
}

CRect CHWIDCheckerDlg::ContentRect() const
{
    CRect cr;
    GetClientRect(&cr);
    const int m = S(24);
    const int btnTop = cr.bottom - m - S(48);
    const int logTop = btnTop - S(16) - S(100);
    return CRect(m, S(140), cr.right - m, logTop - S(16));
}

void CHWIDCheckerDlg::SetLoading(bool loading)
{
    m_loading = loading;
    if (loading)
    {
        m_spinStep = 0;
        SetTimer(1, 70, nullptr);
    }
    else
        KillTimer(1);

    for (CFlatButton* b : { &m_lnkDeselect, &m_lnkRegenerate, &m_btnApply, &m_btnRestore, &m_btnRefresh, &m_btnBaseline })
        b->EnableWindow(!loading);

    SelectTab(m_tab);   // hides every panel while loading
    Invalidate(FALSE);
}

void CHWIDCheckerDlg::StartLoad()
{
    if (m_loading)
        return;
    if (m_worker.joinable())
        m_worker.join();

    m_shown.clear();
    m_cards.Clear();
    m_log.clear();
    m_result = LoadResult();
    SetLoading(true);
    const HWND hwnd = m_hWnd;
    m_worker = std::thread([this, hwnd]
    {
        CollectData(m_result);
        ::PostMessage(hwnd, WM_APP + 10, 0, 0);
    });
}

LRESULT CHWIDCheckerDlg::OnLoadDone(WPARAM, LPARAM)
{
    if (m_worker.joinable())
        m_worker.join();
    ApplyData(m_result);
    SetLoading(false);
    UpdateSelectionLink();
    m_cards.Invalidate(FALSE);
    return 0;
}

void CHWIDCheckerDlg::OnTimer(UINT_PTR id)
{
    if (id == 1 && m_loading)
    {
        m_spinStep = (m_spinStep + 1) % 12;
        InvalidateRect(ContentRect(), FALSE);
    }
    else
        CDialogEx::OnTimer(id);
}

std::vector<CardView> CHWIDCheckerDlg::BuildViews() const
{
    std::vector<CardView> views;
    for (const CardInfo& info : m_all)
    {
        CardView v;
        v.key = SourceKeyForCard(info.title, info.subtitle);
        v.title = info.title;
        v.value = info.original;
        v.kind = info.kind;
        v.sources = &info.sources;
        views.push_back(v);
    }
    return views;
}

// Runs the checks on the values currently shown and puts the findings on the cards, the verdict
// chip and the log. Also used after the baseline is re-saved (no need to read everything again).
void CHWIDCheckerDlg::RunAnalysis()
{
    const std::vector<CardView> views = BuildViews();
    m_analysis = Analyze(views, m_kernelA, m_kernelB, m_driverOk);

    for (size_t i = 0; i < m_all.size(); ++i)
    {
        m_all[i].findings = m_analysis.CardFindings(views[i].key);
        m_all[i].flag = m_analysis.CardSeverity(views[i].key);
    }
    ShowSection(m_hw.Selected());

    // Replace the previous analysis line, if any.
    const CString line = L"Analysis: " + m_analysis.Summary() + L"  (click the verdict for details)";
    for (auto& entry : m_log)
        if (entry.second.Left(9) == L"Analysis:")
        {
            entry.second = line;
            Invalidate(FALSE);
            return;
        }
    m_log.push_back({ CTime::GetCurrentTime().Format(L"%H:%M:%S"), line });
}

void CHWIDCheckerDlg::OnSaveBaseline()
{
    if (m_all.empty())
        return;
    if (ThemeBox::Show(this, L10n(Str::BaselineTitle), L10n(Str::BaselineAsk),
                       ThemeBox::Icon::Question, ThemeBox::Buttons::YesNo) != IDYES)
        return;

    if (!SaveBaseline(BuildViews()))
    {
        ThemeBox::Show(this, L10n(Str::BaselineTitle), L10n(Str::BaselineFail), ThemeBox::Icon::Warning);
        return;
    }
    RunAnalysis();
    m_cards.Invalidate(FALSE);
    Invalidate(FALSE);
}

void CHWIDCheckerDlg::ShowFindings()
{
    ThemeBox::ShowFindings(this, m_analysis, BuildViews());
}

// The link names the action it will perform: DESELECT ALL while every card is selected,
// SELECT ALL otherwise.
void CHWIDCheckerDlg::SyncChecked()
{
    for (size_t k = 0; k < m_shown.size() && static_cast<int>(k) < m_cards.CardCount(); ++k)
        if (m_shown[k] < m_all.size())
            m_all[m_shown[k]].checked = m_cards.IsChecked(static_cast<int>(k));
}

int CHWIDCheckerDlg::CheckedTotal() const
{
    return static_cast<int>(std::count_if(m_all.begin(), m_all.end(), [](const CardInfo& c) { return c.checked; }));
}

void CHWIDCheckerDlg::UpdateSelectionLink()
{
    if (!m_lnkDeselect.GetSafeHwnd())
        return;

    // Per menu item "selected / total" for the left menu (0 = All).
    SyncChecked();
    std::vector<std::pair<int, int>> counts(HwCategoryCount() + 1);
    for (size_t i = 0; i < m_all.size(); ++i)
    {
        const int item = m_allCat[i] + 1;
        counts[0].second++;
        if (m_all[i].checked) counts[0].first++;
        if (item >= 1 && item < static_cast<int>(counts.size()))
        {
            counts[item].second++;
            if (m_all[i].checked) counts[item].first++;
        }
    }
    m_hw.SetCounts(counts);
    InvalidateRect(m_rcStatus, FALSE);
    m_lnkDeselect.SetWindowText(m_cards.AllChecked() ? L10n(Str::DeselectAll) : L10n(Str::SelectAll));
    m_lnkDeselect.Invalidate(FALSE);
    InvalidateRect(m_rcSection, FALSE);   // the selected/total count in the section label
}

void CHWIDCheckerDlg::OnToggleSelectAll()
{
    m_cards.SetAllChecked(!m_cards.AllChecked());   // notifies us, which refreshes the link
}

LRESULT CHWIDCheckerDlg::OnSelectionChanged(WPARAM, LPARAM)
{
    UpdateSelectionLink();
    return 0;
}

// REFRESH (all): re-reads every current value via RefreshIdentifiers(), clears all CHANGED
// fields, rebuilds the cards and the log.
void CHWIDCheckerDlg::OnRefresh()
{
    StartLoad();
}

// APPLY SELECTED: only gathers the input. For every checked card whose CHANGED field is not empty
// and differs from ORIGINAL, it reads the CHANGED text (get only, nothing is set). The apply step
// itself (ApplyIdentifiers in HwidCollector.h) is intentionally not called here yet.
void CHWIDCheckerDlg::OnApply()
{
    std::vector<Identifier> changed;
    for (int i = 0; i < m_cards.CardCount(); ++i)
    {
        if (!m_cards.IsChecked(i))
            continue;
        const CardInfo& c = m_cards.GetInfo(i);
        CString value = c.changed;
        value.Trim();
        if (value.IsEmpty() || value == c.original)
            continue;
        changed.push_back(Identifier{ c.title, c.subtitle, value, c.kind, c.origin });
    }

    if (changed.empty())
    {
        ThemeBox::Show(this, L10n(Str::ApplyTitle), L10n(Str::ApplyNothing));
        return;
    }

    // TODO: pass `changed` to ApplyIdentifiers(changed) once that is implemented.
    CString list;
    for (const Identifier& id : changed)
        list += L"\n  \x2022 " + id.title + (id.subtitle.IsEmpty() ? CString() : L" (" + id.subtitle + L")") + L": " + id.value;
    ThemeBox::Show(this, L10n(Str::ApplyTitle), CString(L10n(Str::ApplyCollected)) + list);
}

// RESTORE ORIGINAL: undoes what a MAC changer left behind by removing the adapter's "NetworkAddress"
// override, which returns the adapter to its hardware address. That is the one value that can be put
// back this way. MachineGuid, Product ID, computer name, volume / disk / SMBIOS serials are not
// written by this tool (and a spoofer that changed them at driver or firmware level cannot be undone from here).
void CHWIDCheckerDlg::OnRestore()
{
    CWaitCursor wait;
    const std::vector<IdentifierOpResult> found = RestoreMacOverrides(false);
    if (found.empty())
    {
        ThemeBox::Show(this, L10n(Str::RestoreTitle), L10n(Str::RestoreNothing));
        return;
    }

    CString list;
    for (const IdentifierOpResult& r : found)
        list += L"\n  \x2022 " + r.title + L": " + r.message;
    if (ThemeBox::Show(this, L10n(Str::RestoreTitle),
                       CString(L10n(Str::RestoreFound)) + list + L"\n\n" + L10n(Str::RestoreAsk),
                       ThemeBox::Icon::Question, ThemeBox::Buttons::YesNo) != IDYES)
        return;

    CString report;
    for (const IdentifierOpResult& r : RestoreMacOverrides(true))
        report += (report.IsEmpty() ? L"" : L"\n") + CString(r.ok ? L10n(Str::Ok) : L10n(Str::Failed)) + L"  " + r.title + L": " + r.message;
    ThemeBox::Show(this, L10n(Str::RestoreTitle), report);

    OnRefresh();   // read everything again to show the result
}

// REGENERATE (all): for each card, ask GenerateChangedValue() for a new value and show it in
// the CHANGED field. The generators themselves are stubs for now, so the fields stay empty
// until they are implemented.
void CHWIDCheckerDlg::OnRegenerate()
{
    for (int i = 0; i < m_cards.CardCount(); ++i)
    {
        const CardInfo& c = m_cards.GetInfo(i);
        const Identifier original{ c.title, c.subtitle, c.original, c.kind };
        m_cards.SetChanged(i, GenerateChangedValue(original));
    }
    m_cards.Invalidate(FALSE);
}

// Language picked in the settings panel: relabel the buttons and repaint everything.
LRESULT CHWIDCheckerDlg::OnLanguageChanged(WPARAM, LPARAM)
{
    ApplyLanguage();
    return 0;
}

void CHWIDCheckerDlg::ApplyLanguage()
{
    m_lnkRegenerate.SetWindowText(L10n(Str::Regenerate));
    m_btnApply.SetWindowText(L10n(Str::ApplySelected));
    m_btnRestore.SetWindowText(L10n(Str::RestoreOriginal));
    m_btnBaseline.SetWindowText(L10n(Str::SaveBaseline));
    m_btnRefresh.SetWindowText(L10n(Str::Refresh));
    m_games.Relabel();
    UpdateSelectionLink();

    CRect cr;
    GetClientRect(&cr);
    Layout(cr.right, cr.bottom);   // button widths depend on the label length
    for (CFlatButton* b : { &m_lnkDeselect, &m_lnkRegenerate, &m_btnApply, &m_btnRestore, &m_btnRefresh, &m_btnBaseline })
        b->Invalidate(FALSE);
    m_settings.Invalidate(FALSE);
    Invalidate(FALSE);
}

// Per-card icon: same for the single card at `index`.
LRESULT CHWIDCheckerDlg::OnRegenerateCard(WPARAM, LPARAM)
{
    return 0;
}

// ------------------------------------------------------------------ layout

void CHWIDCheckerDlg::Layout(int cx, int cy)
{
    if (!m_cards.GetSafeHwnd() || !m_btnRefresh.GetSafeHwnd())   // last control created in OnInitDialog
        return;

    const int m = S(24);

    // Tabs live in the top bar, centered between the title block and the status pill.
    const int tabsW = S(330);
    const int tabsMinLeft = m + S(250);                 // keep clear of the title/subtitle
    const int tabsMaxRight = cx - m - S(240) - S(16);   // keep clear of the status pill
    int tabsLeft = (std::max)((cx - tabsW) / 2, tabsMinLeft);
    tabsLeft = (std::min)(tabsLeft, tabsMaxRight - tabsW);
    m_rcTabs = CRect(tabsLeft, S(28), tabsLeft + tabsW, S(68));
    m_rcSection = CRect(m, S(106), cx - m, S(128));

    const int btnH = S(48);
    const int btnTop = cy - m - btnH;
    const int logTop = btnTop - S(16) - S(100);
    m_rcLog = CRect(m, logTop, cx - m, logTop + S(100));

    // Panels span the full width; each reserves a 14px gutter on its right for the scroll thumb.
    const CRect content(m, S(140), cx - m, logTop - S(16));
    const int sideW = S(230);
    m_hw.MoveWindow(content.left, content.top, sideW, (std::max)(0, content.Height()));
    const CRect cardsArea(content.left + sideW + S(14), content.top, content.right, content.bottom);
    m_cards.MoveWindow(cardsArea.left, cardsArea.top, cardsArea.Width(), (std::max)(0, cardsArea.Height()));
    for (CWnd* panel : { static_cast<CWnd*>(&m_games), static_cast<CWnd*>(&m_settings) })
        panel->MoveWindow(content.left, content.top, content.Width(), (std::max)(0, content.Height()));

    // Section links (right aligned; leave room for the card panel's scroll gutter)
    CClientDC cdc(this);
    const int padX = S(28);
    const int regenW = Measure(cdc, L10n(Str::Regenerate), Font::Button).cx + padX;
    // Sized for the longer label so the button does not move when its text switches.
    const int deselW = (std::max)(Measure(cdc, L10n(Str::DeselectAll), Font::Button).cx,
                                  Measure(cdc, L10n(Str::SelectAll), Font::Button).cx) + padX;
    const int smallH = S(32);
    const int smallTop = m_rcSection.top + (m_rcSection.Height() - smallH) / 2;
    const int linkRight = cx - m - S(14);
    m_lnkRegenerate.MoveWindow(linkRight - regenW, smallTop, regenW, smallH);
    m_lnkDeselect.MoveWindow(linkRight - regenW - S(12) - deselW, smallTop, deselW, smallH);

    // Bottom row: buttons on the left, driver status on the right
    // Widths follow the label (never below the English size) so longer translations fit.
    auto fit = [&](Str id, int minW) { return (std::max)(S(minW), static_cast<int>(Measure(cdc, L10n(id), Font::Button).cx) + padX); };
    const int applyW = fit(Str::ApplySelected, 220), restoreW = fit(Str::RestoreOriginal, 200);
    const int refreshW = fit(Str::Refresh, 110), baselineW = fit(Str::SaveBaseline, 160);
    int x = m;
    m_btnApply.MoveWindow(x, btnTop, applyW, btnH);        x += applyW + S(14);
    m_btnRestore.MoveWindow(x, btnTop, restoreW, btnH);    x += restoreW + S(8);
    m_btnRefresh.MoveWindow(x, btnTop, refreshW, btnH);    x += refreshW + S(8);
    m_btnBaseline.MoveWindow(x, btnTop, baselineW, btnH);  x += baselineW;
    m_rcStatus = CRect(x, btnTop, cx - m, btnTop + btnH);

    Invalidate(FALSE);
}

void CHWIDCheckerDlg::OnSize(UINT type, int cx, int cy)
{
    CDialogEx::OnSize(type, cx, cy);
    if (type != SIZE_MINIMIZED)
        Layout(cx, cy);
}

void CHWIDCheckerDlg::OnGetMinMaxInfo(MINMAXINFO* info)
{
    info->ptMinTrackSize = { S(980), S(650) };   // the bottom row (four buttons + status) needs this width
    CDialogEx::OnGetMinMaxInfo(info);
}

CRect CHWIDCheckerDlg::TabRect(int i) const
{
    CRect inner = m_rcTabs;
    inner.DeflateRect(S(4), S(4));
    const int w = inner.Width() / TabCount;
    return CRect(inner.left + i * w, inner.top, inner.left + (i + 1) * w, inner.bottom);
}

int CHWIDCheckerDlg::HitTab(CPoint pt) const
{
    for (int i = 0; i < TabCount; ++i)
        if (TabRect(i).PtInRect(pt))
            return i;
    return -1;
}

void CHWIDCheckerDlg::SelectTab(int tab)
{
    m_tab = tab;
    const bool show = !m_loading;
    m_hw.ShowWindow(show && tab == TabAll ? SW_SHOW : SW_HIDE);
    m_cards.ShowWindow(show && tab == TabAll ? SW_SHOW : SW_HIDE);
    m_games.ShowWindow(show && tab == TabGames ? SW_SHOW : SW_HIDE);
    m_settings.ShowWindow(show && tab == TabSettings ? SW_SHOW : SW_HIDE);
    m_lnkDeselect.ShowWindow(show && tab == TabAll ? SW_SHOW : SW_HIDE);
    m_lnkRegenerate.ShowWindow(show && tab == TabAll ? SW_SHOW : SW_HIDE);
    InvalidateRect(m_rcTabs, FALSE);
    InvalidateRect(m_rcSection, FALSE);
}

// ------------------------------------------------------------------ painting

void CHWIDCheckerDlg::OnPaint()
{
    BufferedPaint bp(this);
    CDC& dc = bp.DC();
    const CRect& rc = bp.Rect();
    const int m = S(24);

    dc.FillSolidRect(rc, kBg);

    // Header: icon, title, subtitle, status pill
    if (m_headerIcon)
        DrawIconEx(dc, m, S(24), m_headerIcon, S(48), S(48), 0, nullptr, DI_NORMAL);
    const int titleRight = m_rcTabs.left - S(16);
    Text(dc, L"HWID Checker", CRect(m + S(64), S(22), titleRight, S(50)), Font::Title, kText);
    Text(dc, L10n(Str::Subtitle), CRect(m + S(64), S(50), titleRight, S(70)), Font::Subtitle, kTextDim);

    // Status pill: same look as the old ADMINISTRATOR pill, now showing how the values were read.
    const CString state = m_driverOk ? L10n(Str::KernelDriver) : L10n(Str::UserModeOnly);
    const COLORREF stateColor = m_driverOk ? kGreen : kOrange;
    CString pillText = state;
    pillText.MakeUpper();
    const int pillW = (std::min)((std::max)(S(160), static_cast<int>(Measure(dc, pillText, Font::Caps).cx) + S(46)), S(240));
    const CRect pill(rc.right - m - pillW, S(31), rc.right - m, S(65));
    RoundRect(dc, pill, pill.Height() / 2, kSurface, kBorder);
    Circle(dc, pill.left + S(20), pill.CenterPoint().y, S(4), stateColor);
    Text(dc, pillText, CRect(pill.left + S(32), pill.top, pill.right - S(10), pill.bottom), Font::Caps, kText);

    dc.FillSolidRect(m, S(90), rc.Width() - 2 * m, (std::max)(1, S(1)), kBorder);

    // Tabs (segmented control)
    RoundRect(dc, m_rcTabs, S(12), kSurface, kBorder);
    for (int i = 0; i < TabCount; ++i)
    {
        const CRect t = TabRect(i);
        COLORREF color = kTextDim;
        if (i == m_tab)
        {
            RoundRect(dc, t, S(9), kOrange);
            color = kOnAccent;
        }
        else if (i == m_hoverTab)
        {
            RoundRect(dc, t, S(9), kSurfaceHi);
            color = kText;
        }
        Text(dc, TabName(i), t, Font::Tab, color, kCenter);
    }

    // Section label
    CString section = SectionName(m_tab);
    if (m_tab == TabAll)
    {
        // Name dim, selected/total count bold and bright.
        section += L"  \x2022  ";
        Text(dc, section, m_rcSection, Font::Caps, kTextFaint);
        CString count;
        count.Format(L"%d/%d", CheckedTotal(), static_cast<int>(m_all.size()));
        CRect cr = m_rcSection;
        cr.left += static_cast<int>(Measure(dc, section, Font::Caps).cx);
        Text(dc, count, cr, Font::Caps, kText);
    }
    else
        Text(dc, section, m_rcSection, Font::Caps, kTextFaint);

    // Verdict chip: overall result of the spoofing checks (click for the list of findings)
    m_rcVerdict.SetRectEmpty();
    if (m_tab == TabAll && !m_all.empty())
    {
        const CString text = m_analysis.Summary();
        CString labelFull = section;
        labelFull.AppendFormat(L"%d/%d", CheckedTotal(), static_cast<int>(m_all.size()));
        const int left = m_rcSection.left + static_cast<int>(Measure(dc, labelFull, Font::Caps).cx) + S(24);
        CRect links;
        m_lnkDeselect.GetWindowRect(&links);
        ScreenToClient(&links);
        const int right = (std::min)(static_cast<int>(links.left) - S(12),
                                     left + static_cast<int>(Measure(dc, text, Font::Caps).cx) + S(44));
        if (right - left >= S(140))
        {
            m_rcVerdict = CRect(left, m_rcSection.CenterPoint().y - S(14), right, m_rcSection.CenterPoint().y + S(14));
            const COLORREF color = VerdictColor();
            const COLORREF bg = color == kRed ? kRedBg : (color == kGreen ? kGreenBg : kOrangeBg);
            RoundRect(dc, m_rcVerdict, m_rcVerdict.Height() / 2, bg);
            Circle(dc, m_rcVerdict.left + S(16), m_rcVerdict.CenterPoint().y, S(4), color);
            Text(dc, text, CRect(m_rcVerdict.left + S(28), m_rcVerdict.top, m_rcVerdict.right - S(12), m_rcVerdict.bottom),
                 Font::Caps, color);
        }
    }

    // Spinner in the center of the content area while reading
    if (m_loading)
    {
        const CRect area = ContentRect();
        const CPoint c = area.CenterPoint();
        const int radius = S(26);
        for (int i = 0; i < 12; ++i)
        {
            const double ang = i * 3.14159265358979 / 6.0;
            const int age = (m_spinStep - i + 12) % 12;          // 0 = head, fades behind it
            const int t = 255 - age * 18;                        // blend factor toward orange
            const COLORREF col = RGB(GetRValue(kBorder) + (GetRValue(kOrange) - GetRValue(kBorder)) * t / 255,
                                     GetGValue(kBorder) + (GetGValue(kOrange) - GetGValue(kBorder)) * t / 255,
                                     GetBValue(kBorder) + (GetBValue(kOrange) - GetBValue(kBorder)) * t / 255);
            Circle(dc, c.x + static_cast<int>(radius * sin(ang)), c.y - static_cast<int>(radius * cos(ang)), S(4), col);
        }
        Text(dc, L10n(Str::Reading), CRect(area.left, c.y + radius + S(18), area.right, c.y + radius + S(42)),
             Font::Small, kTextDim, kCenter);
        CString progress;
        progress.Format(L10n(Str::LoadedCategories), static_cast<int>(m_hwDone), HwCategoryCount());
        Text(dc, progress, CRect(area.left, c.y + radius + S(46), area.right, c.y + radius + S(68)),
             Font::Small, kOrange, kCenter);
    }

    // Log
    RoundRect(dc, m_rcLog, S(12), kField, kBorder);
    Text(dc, L10n(Str::Log), CRect(m_rcLog.left + S(18), m_rcLog.top + S(10), m_rcLog.right, m_rcLog.top + S(30)),
         Font::Caps, kTextFaint);
    ClampLogScroll();
    dc.SaveDC();
    dc.IntersectClipRect(m_rcLog.left + S(2), m_rcLog.top + S(32), m_rcLog.right - S(2), m_rcLog.bottom - S(4));
    for (size_t i = 0; i < m_log.size(); ++i)
    {
        const int y = m_rcLog.top + S(34) + static_cast<int>(i) * S(20) - m_logScroll;
        if (y + S(18) < m_rcLog.top + S(32) || y > m_rcLog.bottom)
            continue;
        Text(dc, m_log[i].first, CRect(m_rcLog.left + S(18), y, m_rcLog.left + S(90), y + S(18)), Font::MonoSmall, kTextFaint);
        Text(dc, m_log[i].second, CRect(m_rcLog.left + S(96), y, m_rcLog.right - S(24), y + S(18)), Font::MonoSmall, kTextDim);
    }
    dc.RestoreDC(-1);
    CRect logThumb;
    if (LogThumbRect(logThumb))
        RoundRect(dc, logThumb, S(2), m_logDragging ? kTextFaint : kBorder);

    // Status (right side of the button row): identifier count only
    CString rest;
    rest.Format(L"%d identifiers", static_cast<int>(m_all.size()));
    const int restW = Measure(dc, rest, Font::Button).cx;
    Text(dc, rest, CRect(m_rcStatus.right - restW, m_rcStatus.top, m_rcStatus.right, m_rcStatus.bottom), Font::Button, kTextDim);
}

// ------------------------------------------------------------------ log scrolling

int CHWIDCheckerDlg::LogViewHeight() const { return m_rcLog.Height() - S(34) - S(6); }
int CHWIDCheckerDlg::LogContentHeight() const { return static_cast<int>(m_log.size()) * S(20); }

void CHWIDCheckerDlg::ClampLogScroll()
{
    m_logScroll = (std::max)(0, (std::min)(m_logScroll, LogContentHeight() - LogViewHeight()));
}

bool CHWIDCheckerDlg::LogThumbRect(CRect& out) const
{
    const int content = LogContentHeight(), view = LogViewHeight();
    if (view <= 0 || content <= view)
        return false;
    const int trackTop = m_rcLog.top + S(34), track = view;
    const int thumb = (std::max)(S(20), MulDiv(track, view, content));
    const int top = trackTop + MulDiv(track - thumb, m_logScroll, content - view);
    out = CRect(m_rcLog.right - S(12), top, m_rcLog.right - S(8), top + thumb);
    return true;
}

void CHWIDCheckerDlg::OnLButtonUp(UINT flags, CPoint pt)
{
    if (m_logDragging)
        ReleaseCapture();
    CDialogEx::OnLButtonUp(flags, pt);
}

void CHWIDCheckerDlg::OnCaptureChanged(CWnd* wnd)
{
    if (m_logDragging)
    {
        m_logDragging = false;
        InvalidateRect(m_rcLog, FALSE);
    }
    CDialogEx::OnCaptureChanged(wnd);
}

// ------------------------------------------------------------------ mouse

COLORREF CHWIDCheckerDlg::VerdictColor() const
{
    switch (m_analysis.verdict)
    {
    case Verdict::NoSigns: return kGreen;
    case Verdict::Likely:  return kRed;
    default:               return kOrange;   // suspicious, or limited (driver not loaded)
    }
}

void CHWIDCheckerDlg::OnLButtonDown(UINT flags, CPoint pt)
{
    if (!m_rcVerdict.IsRectEmpty() && m_rcVerdict.PtInRect(pt))
    {
        ShowFindings();
        return;
    }
    CRect thumb;
    if (LogThumbRect(thumb))
    {
        thumb.InflateRect(S(6), 0);
        if (thumb.PtInRect(pt))
        {
            m_logDragging = true;
            m_logDragStartY = pt.y;
            m_logDragStartScroll = m_logScroll;
            SetCapture();
            InvalidateRect(m_rcLog, FALSE);
            return;
        }
    }
    const int tab = HitTab(pt);
    if (tab >= 0 && tab != m_tab)
        SelectTab(tab);
    CDialogEx::OnLButtonDown(flags, pt);
}

void CHWIDCheckerDlg::OnMouseMove(UINT flags, CPoint pt)
{
    if (m_logDragging)
    {
        CRect thumb;
        if (LogThumbRect(thumb))
        {
            const int range = LogViewHeight() - thumb.Height();
            if (range > 0)
            {
                m_logScroll = m_logDragStartScroll + MulDiv(pt.y - m_logDragStartY, LogContentHeight() - LogViewHeight(), range);
                ClampLogScroll();
                InvalidateRect(m_rcLog, FALSE);
            }
        }
        return;
    }
    if (!m_trackingMouse)
    {
        TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, m_hWnd, 0 };
        m_trackingMouse = TrackMouseEvent(&tme) != FALSE;
    }

    const int hover = HitTab(pt);
    if (hover != m_hoverTab)
    {
        m_hoverTab = hover;
        InvalidateRect(m_rcTabs, FALSE);
    }
    CDialogEx::OnMouseMove(flags, pt);
}

void CHWIDCheckerDlg::OnMouseLeave()
{
    m_trackingMouse = false;
    if (m_hoverTab != -1)
    {
        m_hoverTab = -1;
        InvalidateRect(m_rcTabs, FALSE);
    }
    CDialogEx::OnMouseLeave();
}

BOOL CHWIDCheckerDlg::OnSetCursor(CWnd* wnd, UINT hitTest, UINT message)
{
    if (wnd == this && hitTest == HTCLIENT)
    {
        CPoint pt;
        GetCursorPos(&pt);
        ScreenToClient(&pt);
        if (HitTab(pt) >= 0 || (!m_rcVerdict.IsRectEmpty() && m_rcVerdict.PtInRect(pt)))
        {
            ::SetCursor(::LoadCursor(nullptr, IDC_HAND));
            return TRUE;
        }
    }
    return CDialogEx::OnSetCursor(wnd, hitTest, message);
}

BOOL CHWIDCheckerDlg::OnMouseWheel(UINT flags, short delta, CPoint pt)
{
    CPoint local = pt;
    ScreenToClient(&local);
    if (m_rcLog.PtInRect(local))
    {
        m_logScroll -= S(40) * delta / WHEEL_DELTA;
        ClampLogScroll();
        InvalidateRect(m_rcLog, FALSE);
        return TRUE;
    }
    if (m_tab == TabAll)
    {
        CRect side;
        m_hw.GetWindowRect(&side);
        CWnd& target = side.PtInRect(pt) ? static_cast<CWnd&>(m_hw) : static_cast<CWnd&>(m_cards);
        return static_cast<BOOL>(target.SendMessage(WM_MOUSEWHEEL, MAKEWPARAM(flags, delta), MAKELPARAM(pt.x, pt.y)));
    }
    return CDialogEx::OnMouseWheel(flags, delta, pt);
}

void CHWIDCheckerDlg::OnClose()
{
    if (m_worker.joinable())
        m_worker.join();
    EndDialog(IDCANCEL);
}

// Menu category (0-based, see HwInfo.cpp) that a card of the driver / user-mode reader belongs to.
static int CategoryOfCard(const CString& title)
{
    if (title == L"Volume Serial Number" || title.Left(14) == L"Physical Disk ") return 0;
    if (title == L"Motherboard")  return 1;
    if (title == L"BIOS")         return 3;
    if (title == L"Processor")    return 6;
    if (title == L"MAC Address")  return 10;
    return 4;   // MachineGuid, Computer Name, Windows Product ID, System (UUID)
}

// Only changes which cards are listed; nothing is read again.
void CHWIDCheckerDlg::ShowSection(int item)
{
    // Remember which of the visible cards are ticked, so switching section keeps the selection.
    SyncChecked();

    m_cards.Clear();
    m_shown.clear();
    for (size_t i = 0; i < m_all.size(); ++i)
        if (item == 0 || m_allCat[i] == item - 1)
        {
            m_cards.AddCard(m_all[i]);
            m_shown.push_back(i);
        }
    UpdateSelectionLink();
    m_cards.Invalidate(FALSE);
    InvalidateRect(m_rcSection, FALSE);
}
