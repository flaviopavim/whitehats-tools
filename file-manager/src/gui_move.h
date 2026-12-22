#pragma once
// "Move by type" page: move only the chosen extensions from one folder to another.
#include "moveby.h"

enum { M_SRC = 2100, M_PSRC, M_DST, M_PDST, M_EXT, M_KEEP, M_FIND, M_MOVE, M_STOP, M_PROG, M_LIST, M_G0 };
static HWND mSrc, mDst, mExt, mKeep, mProg, mList, mSum, mG[NGROUPS]; static std::vector<mv::Plan> mPlan; static bool mBusy = false; static Control mctl;

static void mBusySet(bool b) { mBusy = b; for (int id : {M_FIND, M_MOVE, M_PSRC, M_PDST}) EnableWindow(ctl_(PG_MOVE, id), !b); EnableWindow(ctl_(PG_MOVE, M_STOP), b); }
static void mForget() { mPlan.clear(); ListView_DeleteAllItems(mList); setText(mSum, ""); }   // the preview no longer matches the choices
// a shortcut adds or removes its extensions in the free field, keeping what was typed
static void mToggle(size_t g) {
    std::set<std::string> have = split_exts(text(mExt)), group = split_exts(GROUPS[g].exts); bool on = checked(mG[g]);
    for (auto& e : group) if (on) have.insert(e); else have.erase(e);
    std::string s; for (auto& e : have) s += (s.empty() ? "" : " ") + e; setText(mExt, s);
}
static void mFind() {
    if (mBusy) return; std::string s = trim_s(text(mSrc)), d = trim_s(text(mDst)); std::set<std::string> ex = split_exts(text(mExt)); bool keep = checked(mKeep);
    if (s.empty() || d.empty()) { warn("Choose the source and the destination folders."); return; }
    mForget(); mctl = Control(); mBusySet(true); setText(mSum, "Analyzing…");
    thread([s, d, ex, keep] {
        std::vector<mv::Plan> v; std::string err; try { v = mv::plan(fsys::u8path(s), fsys::u8path(d), ex, keep, mctl); } catch (std::exception& e) { err = e.what(); }
        postFn([v, err] {
            mBusySet(false); if (!err.empty()) { setText(mSum, ""); warn(err, "Move by type"); return; }
            mPlan = v; u64 total = 0; for (size_t i = 0; i < mPlan.size(); i++) { total += mPlan[i].size; if (i < 2000) lvAdd(mList, {mPlan[i].from.u8string(), mPlan[i].to.u8string(), fmt_size(mPlan[i].size)}); }
            setText(mSum, std::to_string(mPlan.size()) + " file(s) · " + fmt_size(total));
        });
    });
}
static void mMove() {
    if (mBusy) return; if (mPlan.empty()) { info("Click “Show what will move” first.", "Move by type"); return; }
    std::string prev; for (size_t i = 0; i < mPlan.size() && i < 60; i++) prev += mPlan[i].to.u8string() + "\r\n"; if (mPlan.size() > 60) prev += "…\r\n";
    if (!ask("Move " + std::to_string(mPlan.size()) + " file(s) to the destination?\r\n\r\n" + prev)) return;
    mctl = Control(); mctl.hook = [](u64 a, u64 t, const std::string&) { postFn([=] { SendMessage(mProg, PBM_SETPOS, t ? (WPARAM)(100 * a / t) : 0, 0); }); };
    mBusySet(true); auto items = mPlan;
    thread([items] {
        std::vector<std::string> errors; size_t done = mv::apply(items, mctl, errors);
        postFn([done, errors, items] {
            mBusySet(false); mForget(); SendMessage(mProg, PBM_SETPOS, 0, 0); setText(mSum, std::to_string(done) + " / " + std::to_string(items.size()) + " moved");
            if (!errors.empty()) { std::string e; for (size_t i = 0; i < errors.size() && i < 20; i++) e += errors[i] + "\r\n"; warn("Some files could not be moved (in use or no permission):\r\n\r\n" + e, "Move by type"); }
        });
    });
}
static void buildMove() {
    int p = PG_MOVE; building = p; pg[p].title = L"Move by type"; pg[p].sub = L"Moves only the file types you choose from one folder to another, for example just the videos, keeping the folders and subfolders or not.";
    HWND l1 = mkLbl(L"Source:"), l2 = mkLbl(L"Destination:"), l3 = mkLbl(L"Extensions:"); mSrc = mkEdit(M_SRC); mkBtn(L"Browse…", M_PSRC); mDst = mkEdit(M_DST); mkBtn(L"Browse…", M_PDST);
    for (size_t i = 0; i < NGROUPS; i++) mG[i] = mkCheck(W(tr(std::string(GROUPS[i].name)) + " (" + GROUPS[i].hint + ")").c_str(), M_G0 + (int)i);
    mExt = mkEdit(M_EXT); mKeep = mkCheck(L"keep folders and subfolders (unchecked: everything in the destination root, repeated names get a number in front)", M_KEEP, true);
    mkBtn(L"Show what will move", M_FIND, 1); mkBtn(L"Move", M_MOVE, 2); mkBtn(L"Stop", M_STOP); EnableWindow(ctl_(p, M_STOP), FALSE); mProg = mk(PROGRESS_CLASSW, L"", 0, M_PROG); mSum = mkLbl(L"", cMUTED);
    mList = mkList(M_LIST); lvInit(mList, {{L"File", 420}, {L"Goes to", 420}, {L"Size", 90}}, {2});
    pg[p].layout = [l1, l2, l3](int w, int h) {
        const int P = PG_MOVE; pg[P].cards.clear(); card(P, 24, 78, w - 48, 108, L"Folders", L"1"); card(P, 24, 194, w - 48, 176, L"What to move", L"2"); card(P, 24, 378, w - 48, h - 390, L"Files", L"3");
        at(l1, 38, 118, 80, 20); at(mSrc, 124, 114, w - 124 - 150, 24); at(ctl_(P, M_PSRC), w - 24 - 14 - 100, 113, 100, 26);
        at(l2, 38, 150, 80, 20); at(mDst, 124, 146, w - 124 - 150, 24); at(ctl_(P, M_PDST), w - 24 - 14 - 100, 145, 100, 26);
        int cw = (w - 76) / 3; for (size_t i = 0; i < NGROUPS; i++) at(mG[i], 38 + (int)(i % 3) * cw, 232 + (int)(i / 3) * 26, cw - 8, 22);
        at(l3, 38, 300, 80, 20); at(mExt, 124, 296, w - 124 - 38, 24); at(mKeep, 38, 332, w - 76, 22);
        at(ctl_(P, M_FIND), 38, 414, 220, 30); at(ctl_(P, M_MOVE), 266, 414, 130, 30); at(ctl_(P, M_STOP), 404, 414, 80, 30); at(mProg, 496, 421, 180, 16); at(mSum, 690, 420, std::max(80, w - 728), 20);
        at(mList, 38, 454, w - 76, std::max(60, h - 454 - 26));
    };
    pg[p].cmd = [](int id, int ev) {
        if (id == M_PSRC || id == M_PDST) { std::string d = pickFolder(L"Folder"); if (!d.empty()) setText(id == M_PSRC ? mSrc : mDst, d); }
        else if (id >= M_G0 && id < M_G0 + (int)NGROUPS) mToggle(id - M_G0);
        else if (id == M_KEEP) mForget(); else if ((id == M_SRC || id == M_DST || id == M_EXT) && ev == EN_CHANGE) mForget();
        else if (id == M_FIND) mFind(); else if (id == M_MOVE) mMove(); else if (id == M_STOP) mctl.cancel = true;
    };
}
