#pragma once
// "Drive letters" page (included by gui.cpp): give, change or remove the letter of any volume.

enum { W_LIST = 1700, W_LETTER, W_SET, W_REMOVE, W_REFRESH, W_OPEN };
static HWND wList, wLetter, wMsg; static std::vector<vol::Info> wVols; static int wWantDisk = -1; static u64 wWantOff = 0;

static const char* volKind(UINT t) { return t == DRIVE_REMOVABLE ? "Removable (USB, card, floppy)" : t == DRIVE_CDROM ? "CD/DVD/Blu-ray" : t == DRIVE_FIXED ? "Hard disk / SSD" : "Other"; }
static void lettersFillCombo() {
    SendMessage(wLetter, CB_RESETCONTENT, 0, 0); for (char c = 'D'; c <= 'Z'; c++) if (!letter_in_use(c)) comboAdd(wLetter, std::string(1, c) + ":"); SendMessage(wLetter, CB_SETCURSEL, 0, 0);
}
static void lettersRefresh() {
    thread([] { auto v = vol::list(); postFn([v] {
        wVols = v; ListView_DeleteAllItems(wList); int sel = -1;
        for (size_t i = 0; i < wVols.size(); i++) { const vol::Info& x = wVols[i];
            lvAddT(wList, {x.letter ? std::string(1, x.letter) + ":" : "(no letter)", x.disk >= 0 ? std::to_string(x.disk) : "", volKind(x.type), x.fs.empty() ? "no media" : x.fs, x.label, x.size ? fmt_size(x.size) : "", x.system ? "Windows drive" : ""});
            if (x.disk == wWantDisk && x.off == wWantOff) sel = (int)i; }
        if (sel >= 0) { ListView_SetItemState(wList, sel, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED); ListView_EnsureVisible(wList, sel, FALSE); }
        else if (wWantDisk >= 0) setText(wMsg, "That partition has no Windows volume, so it cannot receive a letter. Use “Lost partitions” or “File recovery” on it.");
        wWantDisk = -1; lettersFillCombo(); }); });
}
static void lettersApply(bool remove) {
    int i = lvSel(wList); if (i < 0 || i >= (int)wVols.size()) { info("Select a volume in the list."); return; }
    vol::Info v = wVols[i]; char to = 0;
    if (!remove) { std::string t = text(wLetter); if (t.empty()) { warn("Choose a free letter."); return; } to = t[0]; }
    if (!gAdmin) { warn("Run as administrator to change drive letters."); return; }
    if (v.letter && !v.system && !ask(std::string(remove ? "Remove the letter " : "Change the letter ") + v.letter + ":?\r\n\r\nPrograms and shortcuts that use this letter will stop finding it. No file is changed.")) return;
    try {
        vol::set_letter(v, to); setText(wMsg, remove ? std::string("Letter removed.") : std::string("The volume is now ") + to + ":");
        if (!remove && v.fs == "RAW") info("This volume is RAW. If Windows offers to format it, click Cancel: formatting makes recovery much harder.\r\n\r\nUse “File recovery” to copy your files to another disk.", "RAW volume");
    } catch (std::exception& e) { warn(e.what()); }
    lettersRefresh();
}
static void buildLetters() {
    int p = PG_LETTERS; building = p; pg[p].title = L"Drive letters"; pg[p].sub = L"Every disk, USB drive, card, CD/DVD and floppy volume, with or without a letter. Changing a letter writes nothing to the media.";
    wList = mkList(W_LIST); lvInit(wList, {{L"Letter", 90}, {L"Disk", 50}, {L"Type", 210}, {L"File system", 100}, {L"Label", 180}, {L"Size", 100}, {L"Note", 200}}, {5});
    HWND l = mkLbl(L"New letter:"); wLetter = mkCombo(W_LETTER); mkBtn(L"Assign or change letter", W_SET, 1); mkBtn(L"Remove letter", W_REMOVE); mkBtn(L"↻ Refresh", W_REFRESH); mkBtn(L"Open in Explorer", W_OPEN); wMsg = mkLbl(L"", cMUTED);
    pg[p].layout = [l](int w, int h) { const int P = PG_LETTERS; pg[P].cards.clear(); card(P, 24, 78, w - 48, h - 90, L"Volumes");
        at(wList, 38, 116, w - 76, std::max(80, h - 230)); int y = h - 100; at(l, 38, y + 6, 90, 20); atc(wLetter, 132, y + 2, 80); at(ctl_(P, W_SET), 224, y, 220, 30); at(ctl_(P, W_REMOVE), 452, y, 140, 30); at(ctl_(P, W_OPEN), 600, y, 160, 30); at(ctl_(P, W_REFRESH), 768, y, 110, 30); at(wMsg, 38, y + 40, w - 76, 34); };
    pg[p].cmd = [](int id, int) {
        if (id == W_SET) lettersApply(false); else if (id == W_REMOVE) lettersApply(true); else if (id == W_REFRESH) { setText(wMsg, ""); lettersRefresh(); }
        else if (id == W_OPEN) { int i = lvSel(wList); if (i >= 0 && i < (int)wVols.size() && wVols[i].letter) { wchar_t root[] = {(wchar_t)wVols[i].letter, L':', L'\\', 0}; ShellExecuteW(hMain, L"open", root, 0, 0, SW_SHOWNORMAL); } } };
}
