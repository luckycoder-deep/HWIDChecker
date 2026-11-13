#pragma once

#include <afxwin.h>
#include <vector>
#include "HwidAnalysis.h"

// Dark-theme replacements for MessageBox, plus the findings table.
namespace ThemeBox
{
    enum class Icon { Info, Warning, Error, Question };
    enum class Buttons { Ok, YesNo };

    // Modal message. Returns IDOK, or IDYES / IDNO (Esc and the close button count as IDNO).
    INT_PTR Show(CWnd* parent, const CString& title, const CString& text,
                 Icon icon = Icon::Info, Buttons buttons = Buttons::Ok);

    // Modal table of every finding (severity | item | finding), strongest first, with a COPY button.
    void ShowFindings(CWnd* parent, const Analysis& analysis, const std::vector<CardView>& cards);
}
