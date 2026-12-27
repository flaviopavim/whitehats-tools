#pragma once
// "Windows repair" page (included by gui.cpp): SFC, DISM and chkdsk with their real output.
#include "winfix.h"

enum { U_WSFC = 1600, U_WCHECK, U_WSCAN, U_WRESTORE, U_WCHKDSK, U_WSTOP, U_WLOG, U_WMSG, U_WPROG };
static const int WINFIX_BUTTONS[winfix::NOPS] = {U_WSFC, U_WCHECK, U_WSCAN, U_WRESTORE, U_WCHKDSK};
static HWND wfL1, wfL2, wfL3, wfLog, wfMsg, wfProg;
static volatile bool wfStop = false;
static bool wfBusy = false;

static void wfAppend(const std::wstring& s) {
    int n = GetWindowTextLengthW(wfLog);
    SendMessage(wfLog, EM_SETSEL, n, n);
    SendMessageW(wfLog, EM_REPLACESEL, 0, (LPARAM)(s + L"\r\n").c_str());
}

static void wfSetBusy(bool on, bool canStop) {
    wfBusy = on;
    for (int id : WINFIX_BUTTONS) EnableWindow(ctl_(PG_WINFIX, id), !on);
    EnableWindow(ctl_(PG_WINFIX, U_WSTOP), on && canStop);
}

static void wfStart(int index) {
    if (wfBusy) return;
    if (!gAdmin) { warn("Run as administrator to repair Windows."); return; }
    const winfix::Op& op = winfix::OPS[index];
    if (op.modifies && !ask("This may replace damaged Windows files and takes from 5 to 40 minutes. It cannot be stopped halfway: keep the computer on until it finishes. Continue?")) return;
    wfStop = false;
    SetWindowTextW(wfLog, L"");
    SetWindowTextW(wfProg, L"");
    wfSetBusy(true, !op.modifies);
    setText(wfMsg, "Running… the progress appears below.");
    thread([index] {
        int code = winfix::run(index, wfStop, [](const std::wstring& line, bool transient) {
            std::wstring copy = line;
            postFn([copy, transient] { if (transient) SetWindowTextW(wfProg, copy.c_str()); else wfAppend(copy); });
        });
        postFn([code] {
            wfSetBusy(false, false);
            SetWindowTextW(wfProg, L"");
            if (wfStop) setText(wfMsg, "Stopped.");
            else if (code == -1) setText(wfMsg, "Could not start the Windows tool.");
            else if (code == 3010) setText(wfMsg, "Finished. Restart the computer to complete the repair.");
            else if (code == 0) setText(wfMsg, "Finished. Read the result below.");
            else setText(wfMsg, "Finished with a warning or error. Read the result below.");
        });
    });
}

static void buildWinFix() {
    int p = PG_WINFIX; building = p;
    pg[p].title = L"Windows repair";
    pg[p].sub = L"For a Windows that crashes, shows errors or fails to update: the official repair tools, without typing commands.";
    wfL1 = mkLbl(L"Start here: compares the protected Windows files with the originals and replaces the damaged ones.", cMUTED);
    mkBtn(L"Check and repair system files", U_WSFC, 1);
    wfL2 = mkLbl(L"If the step above could not repair everything: check the Windows image and repair it (may download from Windows Update).", cMUTED);
    mkBtn(L"Quick check", U_WCHECK); mkBtn(L"Full scan", U_WSCAN); mkBtn(L"Repair image", U_WRESTORE);
    wfL3 = mkLbl(L"File system of the Windows disk, read only: nothing is changed.", cMUTED);
    mkBtn(L"Check the Windows disk", U_WCHKDSK); mkBtn(L"Stop", U_WSTOP); EnableWindow(ctl_(p, U_WSTOP), FALSE);
    wfMsg = mkLbl(L"", cMUTED); wfProg = mkLbl(L"", cMUTED); wfLog = mkInfo(U_WLOG);
    pg[p].layout = [](int w, int h) {
        const int P = PG_WINFIX; pg[P].cards.clear();
        card(P, 24, 78, w - 48, 92, L"System files (SFC)", L"1");
        card(P, 24, 178, w - 48, 92, L"Windows image (DISM)", L"2");
        card(P, 24, 278, w - 48, 92, L"Windows disk (chkdsk)", L"3");
        at(wfL1, 38, 112, w - 76, 20); at(ctl_(P, U_WSFC), 38, 136, 280, 28);
        at(wfL2, 38, 212, w - 76, 20); at(ctl_(P, U_WCHECK), 38, 236, 150, 28); at(ctl_(P, U_WSCAN), 196, 236, 150, 28); at(ctl_(P, U_WRESTORE), 354, 236, 190, 28);
        at(wfL3, 38, 312, w - 76, 20); at(ctl_(P, U_WCHKDSK), 38, 336, 230, 28); at(ctl_(P, U_WSTOP), 276, 336, 90, 28);
        card(P, 24, 378, w - 48, std::max(160, h - 390), L"Result");
        at(wfMsg, 38, 412, w - 76, 20); at(wfProg, 38, 434, w - 76, 20); at(wfLog, 38, 458, w - 76, std::max(60, h - 458 - 26));
    };
    pg[p].cmd = [](int id, int) {
        if (id == U_WSTOP) wfStop = true;
        for (int i = 0; i < winfix::NOPS; i++)
            if (id == WINFIX_BUTTONS[i]) wfStart(i);
    };
}
