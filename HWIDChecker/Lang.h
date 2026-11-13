#pragma once

#include <afxwin.h>

// UI language support: English, French, Chinese (Simplified), Portuguese (Brazil), Russian.
// Only the interface chrome is translated; hardware values and analysis details stay as read.
enum class Language { English, French, Chinese, Portuguese, Russian, Count };

constexpr UINT WM_LANGUAGE_CHANGED = WM_APP + 20;   // sent by the settings panel to the main dialog

enum class Str
{
    TabAll, TabGames, TabSettings,
    SecIdentifiers, SecGames, SecPreferences,
    Subtitle, Administrator,
    DeselectAll, SelectAll, Regenerate, ApplySelected, RestoreOriginal, SaveBaseline, Refresh,
    Reading, LoadedCategories,      // "Loaded %d of %d categories"
    Log, KernelDriver, UserModeOnly,
    ValuesFmt,                      // "  •  %d values"
    AddGame, NoGames, NoGamesDesc,
    SetStartTitle, SetStartDesc, SetBackupTitle, SetBackupDesc, SetUpdatesTitle, SetUpdatesDesc,
    SetNotifyTitle, SetNotifyDesc, SetLogTitle, SetLogDesc,
    LanguageTitle, LanguageDesc,
    BaselineTitle, BaselineAsk, BaselineFail,
    ApplyTitle, ApplyNothing, ApplyCollected,
    RestoreTitle, RestoreNothing, RestoreFound, RestoreAsk, Ok, Failed,
    Count
};

namespace Lang
{
    void Init();                         // loads the saved language (or picks one from the system UI language)
    Language Current();
    void Set(Language l);                // also saves it
    const wchar_t* Name(Language l);     // native name, e.g. L"Français"
    const wchar_t* T(Str id);
    CString Tr(const CString& english);   // display-time translation of data-driven text (LangText.cpp)
}

inline const wchar_t* L10n(Str id) { return Lang::T(id); }
