#pragma once
// "Repair videos (MP4/MOV)" page.
#include "mp4fix.h"


// ================================================================== repair videos (MP4/MOV without index)
enum { VR_BROKEN = 1300, VR_PBROKEN, VR_REF, VR_PREF, VR_OUT, VR_POUT, VR_RUN, VR_FOLDER, VR_STOP, VR_PROG, VR_LOG, VR_INFO, VR_AUDIO };
static HWND vrBroken, vrRef, vrOut, vrProg, vrLog, vrInfo, vrAudio, vrL[4]; static Control vrctl; static bool vrBusy = false;
static void vrLogAdd(const std::string& s) { int n = GetWindowTextLengthW(vrLog); SendMessage(vrLog, EM_SETSEL, n, n); SendMessageW(vrLog, EM_REPLACESEL, 0, (LPARAM)W(tr(s) + "\r\n").c_str()); }
static void vrBusySet(bool b) { vrBusy = b; for (int id : {VR_RUN, VR_FOLDER, VR_PBROKEN, VR_PREF, VR_POUT}) EnableWindow(ctl_(PG_VREPAIR, id), !b); EnableWindow(ctl_(PG_VREPAIR, VR_STOP), b); }
static std::string vrDefaultOut(const std::string& in) { fsys::path p = fsys::u8path(in); std::string ext = p.extension().u8string(); if (ext.empty()) ext = ".mp4"; return (p.parent_path() / fsys::u8path(p.stem().u8string() + "_reparado" + ext)).u8string(); }
static void vrShowRef() { std::string f = trim_s(text(vrRef)); if (f.empty()) { setText(vrInfo, ""); return; } auto r = mf::read_reference(f); if (!r.ok) { setText(vrInfo, "⚠ " + tr(r.err)); return; } char b[160]; snprintf(b, sizeof b, "%s · %ux%u · %.2f fps", r.hevc ? "H.265" : "H.264", r.w, r.h, (double)r.timescale / r.delta); setText(vrInfo, tr("Valid reference: ") + b); }
static std::string vrSummary(const mf::Result& r) { char b[200]; snprintf(b, sizeof b, " · %llu quadros · %llu quadros-chave · %.1f s", (unsigned long long)r.samples, (unsigned long long)r.keyframes, r.seconds); std::string x = b; if (r.audioFrames) x += " · " + tr("audio: ") + std::to_string(r.audioFrames) + " " + tr("frames"); else if (!r.audioNote.empty()) x += " · " + tr(r.audioNote); return x; }
static void buildVRepair() {
    int p = PG_VREPAIR; building = p; pg[p].title = L"Repair videos (MP4/MOV)"; pg[p].sub = L"Fixes videos that will not open because the index (moov) is missing — common in recovered videos or interrupted recordings. Uses a good video from the SAME camera/phone as a model.";
    vrL[0] = mkLbl(L"Damaged video:"); vrBroken = mkEdit(VR_BROKEN); mkBtn(L"Browse…", VR_PBROKEN); vrL[1] = mkLbl(L"Reference video (one that plays normally):"); vrRef = mkEdit(VR_REF); mkBtn(L"Browse…", VR_PREF); vrInfo = mkLbl(L"", cMUTED);
    vrL[2] = mkLbl(L"Save as:"); vrOut = mkEdit(VR_OUT); mkBtn(L"Browse…", VR_POUT); mkBtn(L"Repair", VR_RUN, 1); mkBtn(L"Repair all in a folder…", VR_FOLDER); mkBtn(L"Stop", VR_STOP); EnableWindow(ctl_(p, VR_STOP), FALSE);
    vrAudio = mkCheck(L"Also recover the audio (the reference must have audio)", VR_AUDIO, true);
    vrL[3] = mkLbl(L"The reference provides codec, resolution, fps and the audio format; the program finds the video and audio frames inside the file data and rebuilds the index. H.264/H.265 video. Audio is split using the reference's frame-start pattern (AAC is experimental: there may be small clicks); PCM and G.711 are exact. Videos with B-frames may play unevenly. The original is never changed.", cMUTED);
    vrProg = mk(PROGRESS_CLASSW, L"", 0, VR_PROG); vrLog = mkInfo(VR_LOG);
    pg[p].layout = [](int w, int h) { const int P = PG_VREPAIR; pg[P].cards.clear(); card(P, 24, 78, w - 48, 306, L"Files", L"1"); card(P, 24, 392, w - 48, h - 404, L"Result", L"2");
        int ex = 130; at(vrL[0], 38, 120, 200, 20); at(vrBroken, 38, 142, w - 76 - 100, 24); at(ctl_(P, VR_PBROKEN), w - 24 - 14 - 90, 141, 90, 26);
        at(vrL[1], 38, 174, 400, 20); at(vrRef, 38, 196, w - 76 - 100, 24); at(ctl_(P, VR_PREF), w - 24 - 14 - 90, 195, 90, 26); at(vrInfo, 38, 224, w - 76, 20);
        at(vrL[2], 38, 252, 100, 20); at(vrOut, 140, 250, w - 76 - 102 - 100, 24); at(ctl_(P, VR_POUT), w - 24 - 14 - 90, 249, 90, 26); (void)ex;
        at(ctl_(P, VR_RUN), 38, 436, 140, 32); at(ctl_(P, VR_FOLDER), 186, 436, 220, 32); at(ctl_(P, VR_STOP), 414, 436, 80, 32); at(vrProg, 506, 444, w - 48 - 506 - 14, 16);
        at(vrAudio, 38, 282, w - 76, 22); at(vrL[3], 38, 310, w - 76, 66); at(vrLog, 38, 480, w - 76, std::max(60, h - 480 - 24)); };
    pg[p].cmd = [](int id, int ev) {
        if (id == VR_PBROKEN) { std::string f = pickFile(false, L"Videos (*.mp4;*.mov;*.m4v;*.3gp)\0*.mp4;*.mov;*.m4v;*.3gp\0All\0*.*\0"); if (!f.empty()) { setText(vrBroken, f); setText(vrOut, vrDefaultOut(f)); } }
        else if (id == VR_PREF) { std::string f = pickFile(false, L"Videos (*.mp4;*.mov;*.m4v;*.3gp)\0*.mp4;*.mov;*.m4v;*.3gp\0All\0*.*\0"); if (!f.empty()) { setText(vrRef, f); vrShowRef(); } }
        else if (id == VR_POUT) { std::string f = pickFile(true, L"MP4 (*.mp4)\0*.mp4\0", L"mp4"); if (!f.empty()) setText(vrOut, f); }
        else if (id == VR_STOP) vrctl.cancel = true;
        else if (id == VR_RUN || id == VR_FOLDER) {
            if (vrBusy) return; std::string ref = trim_s(text(vrRef)); if (ref.empty() || !fsys::is_regular_file(fsys::u8path(ref))) { info("Choose the reference video (a good video from the same camera/phone).", "Repair videos"); return; }
            auto rr = mf::read_reference(ref); if (!rr.ok) { warn(tr(rr.err), "Reference"); return; }
            vrctl = Control(); vrctl.hook = [](u64 a, u64 t, const std::string& m) { postFn([=] { SendMessage(vrProg, PBM_SETPOS, t ? (WPARAM)(100 * a / t) : 0, 0); }); };
            if (id == VR_RUN) { std::string in = trim_s(text(vrBroken)), out = trim_s(text(vrOut)); if (in.empty() || !fsys::is_regular_file(fsys::u8path(in))) { info("Choose the damaged video.", "Repair videos"); return; } if (out.empty()) out = vrDefaultOut(in);
                std::error_code ec; if (fsys::equivalent(fsys::u8path(in), fsys::u8path(out), ec)) { warn("The output file cannot be the original itself.", "Repair videos"); return; }
                if (fsys::exists(fsys::u8path(out)) && !confirmDialog("Overwrite", "Already exists:\n" + out, L"YES", "Replace")) return;
                vrBusySet(true); vrLogAdd("Repairing: " + in);
                bool wantA = checked(vrAudio); thread([in, out, ref, wantA] { auto r = mf::repair(in, ref, out, vrctl, wantA); postFn([=] { vrBusySet(false); SendMessage(vrProg, PBM_SETPOS, 0, 0); if (r.ok) { vrLogAdd("✔ Created: " + out + vrSummary(r)); info(tr("Repaired video:\n") + out + "\n" + vrSummary(r) + "\n\n" + tr("Open it in your player. If the picture looks odd or freezes, try another reference from the same camera."), "Repaired"); } else { vrLogAdd("✖ " + r.err); warn(tr(r.err), "Could not repair"); } }); }); }
            else { std::string dir = pickFolder(L"Folder with the damaged videos"); if (dir.empty()) return; vrBusySet(true); vrLogAdd("Looking for videos without an index in: " + dir);
                bool wantA = checked(vrAudio); thread([dir, ref, wantA] { std::vector<fsys::path> files; std::error_code ec; for (auto& e : fsys::recursive_directory_iterator(fsys::u8path(dir), fsys::directory_options::skip_permission_denied, ec)) { if (!e.is_regular_file(ec)) continue; std::string x = lower(e.path().extension().u8string()); if (x == ".mp4" || x == ".mov" || x == ".m4v" || x == ".3gp") if (e.path().parent_path().filename() != L"repaired") files.push_back(e.path()); }
                    int ok = 0, fail = 0, skip = 0; size_t i = 0; for (auto& f : files) { if (vrctl.cancel) break; i++; std::string fs8 = f.u8string(); if (mf::inspect(fs8).ok) { skip++; continue; }
                        fsys::path od = f.parent_path() / L"repaired"; fsys::create_directories(od, ec); std::string out = (od / f.filename()).u8string(); auto r = mf::repair(fs8, ref, out, vrctl, wantA);
                        postFn([=] { SendMessage(vrProg, PBM_SETPOS, (WPARAM)(100 * i / std::max<size_t>(1, files.size())), 0); vrLogAdd((r.ok ? "✔ " : "✖ ") + fs8 + (r.ok ? vrSummary(r) : " — " + r.err)); }); (r.ok ? ok : fail)++; }
                    postFn([=] { vrBusySet(false); SendMessage(vrProg, PBM_SETPOS, 0, 0); std::string m = std::to_string(ok) + " repaired, " + std::to_string(fail) + " failures, " + std::to_string(skip) + " already had an index (skipped)."; vrLogAdd(m); info(m + "\n\n" + tr("Repaired files are placed in a “reparados” subfolder next to each original."), "Repair videos"); }); }); }
        }
    };
}
