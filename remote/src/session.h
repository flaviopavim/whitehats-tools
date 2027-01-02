#pragma once
// What host and viewer have in common: encrypted link, files and clipboard.
#include "net.h"
#include "sync.h"
#include <set>

struct DirEntry { bool dir; uint64_t size; std::wstring name; };

struct Settings {
    std::wstring server;
    std::string id, token, password;
    bool lanPassword = true;   // ask for the password on the local network too
    bool confirm = false;      // ask the person at this computer before letting anyone in
};

// Meeting point on the internet, already set. It only introduces one computer to the other;
// the "server" key of remote.ini points somewhere else.
inline std::wstring signalUrl(const std::wstring& custom) {
    if (custom == L"off") return L"";  // local network only: never contacts the internet
    return custom.empty() ? L"https://whitehats.com.br/remote-signal/signal.php" : custom;
}

// File transfer, the same in both directions.
class FileTransfer {
    Reliable& stream;
    std::mutex m;
    // COPY: source and destination folder. SYNC: source and destination file. SCAN: folder to list.
    // REMOVE: file to delete, if it is still the same.
    enum Kind { COPY, SYNC, SCAN, REMOVE };
    struct Job { Kind kind; std::wstring from, to; SyncFile file; size_t rootLength = 0; };
    std::deque<Job> queue;
    // synchronization (only the side that connects commands it)
    std::wstring syncLocal, syncRemote;
    SyncTree remoteTree, record;  // record: what has already been equal on both sides
    std::wstring recordPath;
    std::set<std::wstring> expected;  // files we asked for; the other side writes no other one
    bool scanning = false;
    double scanActivity = 0, nextScan = 0;
    uint64_t outTime = 0;  // not zero: receiving a synchronized file
    std::wstring tempPath;
    FILE* in = nullptr;
    FILE* out = nullptr;
    uint64_t inTotal = 0, inDone = 0, outTotal = 0, outDone = 0;
    std::wstring inName, outPath, outName;
    std::vector<DirEntry> listing;
    double lastReport = 0;

    void report(const std::wstring& text, bool force = false) {
        if (!force && nowMs() - lastReport < 300) return;
        lastReport = nowMs();
        if (onStatus) onStatus(text);
    }
    void error(const std::wstring& text) {
        stream.push(Writer(F_ERROR).str(narrow(text)).b);
    }
    static std::wstring percent(uint64_t done, uint64_t total) {
        return std::to_wstring(total ? done * 100 / total : 100) + L"%";
    }

    static std::wstring downloads() {
        PWSTR p = nullptr;
        std::wstring s = exeDir();
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Downloads, 0, nullptr, &p))) s = std::wstring(p) + L"\\";
        CoTaskMemFree(p);
        return s;
    }

    void sendListing(const std::wstring& path) {
        if (path.empty()) {
            DWORD mask = GetLogicalDrives();
            for (int i = 0; i < 26; i++)
                if (mask >> i & 1) {
                    std::string d = { char('A' + i), ':', '\\' };
                    stream.push(Writer(F_ENTRY).u8(1).u64(0).str(d).b);
                }
        } else {
            WIN32_FIND_DATAW f;
            HANDLE h = FindFirstFileW((path + L"*").c_str(), &f);
            int count = 0;
            if (h != INVALID_HANDLE_VALUE) {
                do {
                    if (!wcscmp(f.cFileName, L".") || !wcscmp(f.cFileName, L"..")) continue;
                    if (f.dwFileAttributes & FILE_ATTRIBUTE_SYSTEM) continue;
                    uint64_t size = (uint64_t)f.nFileSizeHigh << 32 | f.nFileSizeLow;
                    std::string name = narrow(f.cFileName);
                    stream.push(Writer(F_ENTRY).u8((f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ? 1 : 0).u64(size).str(name).b);
                } while (++count < 5000 && FindNextFileW(h, &f));
                FindClose(h);
            }
        }
        stream.push(Writer(F_LISTEND).str(narrow(path)).b);
    }

    void beginReceive(uint64_t size, const std::wstring& dir, std::wstring name) {
        abortReceive();
        // the name comes from the other side: it can never contain a path
        size_t cut = name.find_last_of(L"\\/:");
        if (cut != std::wstring::npos) name = name.substr(cut + 1);
        if (name.empty() || name == L"." || name == L"..") name = L"file";
        std::wstring base = dir.empty() ? downloads() : dir;
        if (base.back() != L'\\') base += L'\\';
        size_t dot = name.find_last_of(L'.');
        std::wstring stem = name.substr(0, dot), ext = dot == std::wstring::npos ? L"" : name.substr(dot);
        outPath = base + name;
        for (int i = 1; GetFileAttributesW(outPath.c_str()) != INVALID_FILE_ATTRIBUTES && i < 1000; i++)
            outPath = base + stem + L" (" + std::to_wstring(i) + L")" + ext;
        outName = name;
        outTotal = size;
        outDone = 0;
        outTime = 0;
        tempPath = outPath + L".part";
        if (_wfopen_s(&out, tempPath.c_str(), L"wb")) {
            out = nullptr;
            error(L"could not write " + name);
        }
    }
    void abortReceive() {
        if (!out) return;
        fclose(out);
        out = nullptr;
        DeleteFileW(tempPath.c_str());
    }

    void beginSync(uint64_t size, uint64_t time, const std::wstring& path) {
        abortReceive();
        // the controlled side trusts who authenticated; the other one only accepts what it asked for
        if (!controlled && !expected.erase(path)) return;
        createParents(path);
        outPath = path;
        outName = path.substr(path.find_last_of(L'\\') + 1);
        outTotal = size;
        outDone = 0;
        outTime = time ? time : 1;
        tempPath = path + SYNC_PART;
        if (_wfopen_s(&out, tempPath.c_str(), L"wb")) {
            out = nullptr;
            error(L"could not write " + outName);
        }
    }

    void sendTree(const std::wstring& root) {
        SyncTree tree;
        bool ok = isFolder(root) && scanTree(root, L"", tree);
        if (ok)
            for (auto& kv : tree)
                stream.push(Writer(F_STAT).u64(kv.second.size).u64(kv.second.time).str(narrow(kv.second.name)).b);
        stream.push(Writer(F_SCANEND).u8(ok).b);
    }

    std::string pairName() const { return narrow(syncLocal + L"|" + syncRemote); }

    void pushLocal(const SyncFile& f) { queue.push_back({ SYNC, syncLocal + f.name, syncRemote + f.name }); }
    void pullRemote(const SyncFile& f) {
        std::string from = narrow(syncRemote + f.name);
        std::wstring to = syncLocal + f.name;
        expected.insert(to);
        stream.push(Writer(F_PULL).u16((uint16_t)from.size()).str(from).str(narrow(to)).b);
    }
    void removeLocal(const SyncFile& f) {
        queue.push_back({ REMOVE, syncLocal + f.name, L"", f, syncLocal.size() });
    }
    void removeRemote(const SyncFile& f) {
        stream.push(Writer(F_DELETE).u64(f.size).u64(f.time).u16((uint16_t)syncRemote.size())
                        .str(narrow(syncRemote + f.name)).b);
    }

    // Compares each file with the other side and with the record: whoever changed wins.
    // When both changed, the newer date wins. Returns true when there was something to do.
    bool reconcile(bool remoteOk) {
        SyncTree local;
        if (!remoteOk || !isFolder(syncLocal) || !scanTree(syncLocal, L"", local)) {
            report(L"Synchronization stopped: folder missing, not accessible or with more than " + std::to_wstring(SYNC_LIMIT) + L" files", true);
            return false;
        }
        expected.clear();
        std::set<std::wstring> names;
        for (auto* tree : { &local, &remoteTree, &record })
            for (auto& kv : *tree) names.insert(kv.first);
        SyncTree next;
        int sent = 0, received = 0, removed = 0;
        for (auto& key : names) {
            auto l = local.find(key), r = remoteTree.find(key), old = record.find(key);
            bool here = l != local.end(), there = r != remoteTree.end(), known = old != record.end();
            if (here && there && sameFile(l->second, r->second)) {
                next[key] = l->second;
                continue;
            }
            // only enters the record once both sides are seen equal; until then the previous entry holds
            if (known && (here || there)) next[key] = old->second;
            bool localSame = known && here && sameFile(l->second, old->second);
            bool remoteSame = known && there && sameFile(r->second, old->second);
            if (here && there) {
                if (localSame || (!remoteSame && r->second.time > l->second.time)) { pullRemote(r->second); received++; }
                else { pushLocal(l->second); sent++; }
            } else if (here) {
                if (localSame) { removeLocal(l->second); removed++; }   // deleted on the remote side
                else { pushLocal(l->second); sent++; }
            } else if (there) {
                if (remoteSame) { removeRemote(r->second); removed++; }  // deleted here
                else { pullRemote(r->second); received++; }
            }
        }
        record.swap(next);
        if (!saveRecord(recordPath, pairName(), record)) logLine("sync: could not save the record");
        if (sent || received || removed) {
            logLine("sync: %d to send, %d to receive, %d to delete", sent, received, removed);
            return true;
        }
        report(L"Folders synchronized", true);
        return false;
    }

public:
    std::function<void(const std::wstring&)> onStatus;
    std::function<void(const std::wstring&, const std::vector<DirEntry>&)> onListing;

    bool controlled = false;  // accessed side: answers synchronization requests

    explicit FileTransfer(Reliable& r) : stream(r) {}
    ~FileTransfer() {
        if (in) fclose(in);
        abortReceive();
    }

    void send(const std::wstring& path, const std::wstring& destDir) {
        std::lock_guard<std::mutex> lock(m);
        queue.push_back({ COPY, path, destDir });
    }
    // Folders end with a backslash; empty ones turn it off. saved: where this pair keeps its record.
    void setSync(const std::wstring& local, const std::wstring& remote, const std::wstring& saved) {
        std::lock_guard<std::mutex> lock(m);
        if (local == syncLocal && remote == syncRemote) return;
        syncLocal = local;
        syncRemote = remote;
        expected.clear();
        remoteTree.clear();
        scanning = false;
        nextScan = 0;
        recordPath = saved;
        record = loadRecord(recordPath, pairName());
    }
    void requestList(const std::wstring& path) { stream.push(Writer(F_LIST).str(narrow(path)).b); }
    void requestFile(const std::wstring& path) { stream.push(Writer(F_GET).str(narrow(path)).b); }

    // Feeds the stream as it empties.
    void tick() {
        std::lock_guard<std::mutex> lock(m);
        if (!syncLocal.empty() && !in && queue.empty()) {
            // the list request enters the other side's queue behind the files already asked for
            if (!scanning && nowMs() >= nextScan) {
                scanning = true;
                scanActivity = nowMs();
                remoteTree.clear();
                stream.push(Writer(F_SCAN).str(narrow(syncRemote)).b);
            } else if (scanning && !out && nowMs() - scanActivity > 15000) {
                report(L"No answer to the synchronization: update the program on the other computer", true);
                scanActivity = nowMs();
            }
        }
        while (stream.queued() < 1024) {
            if (!in) {
                if (queue.empty()) return;
                Job job = queue.front();
                queue.pop_front();
                if (job.kind == SCAN) {
                    sendTree(job.from);
                    continue;
                }
                if (job.kind == REMOVE) {
                    if (removeSynced(job.from, job.rootLength, job.file)) logLine("sync: deleted %s", narrow(job.from).c_str());
                    return;  // one at a time: the Recycle Bin is slow and the connection cannot stop
                }
                inName = job.from.substr(job.from.find_last_of(L'\\') + 1);
                if (_wfopen_s(&in, job.from.c_str(), L"rb")) {
                    in = nullptr;
                    report(L"Could not open " + inName, true);
                    error(L"could not open " + inName);
                    continue;
                }
                _fseeki64(in, 0, SEEK_END);
                inTotal = _ftelli64(in);
                _fseeki64(in, 0, SEEK_SET);
                inDone = 0;
                if (job.kind == SYNC) {
                    FILETIME t = {};
                    GetFileTime((HANDLE)_get_osfhandle(_fileno(in)), nullptr, nullptr, &t);
                    uint64_t time = (uint64_t)t.dwHighDateTime << 32 | t.dwLowDateTime;
                    stream.push(Writer(F_PUT).u64(inTotal).u64(time).str(narrow(job.to)).b);
                } else {
                    std::string dir = narrow(job.to);
                    stream.push(Writer(F_BEGIN).u64(inTotal).u16((uint16_t)dir.size()).str(dir).str(narrow(inName)).b);
                }
            }
            uint8_t buf[CHUNK];
            size_t n = fread(buf, 1, sizeof(buf), in);
            if (n) {
                stream.push(Writer(F_DATA).raw(buf, n).b);
                inDone += n;
                report(L"Sending " + inName + L" " + percent(inDone, inTotal));
            }
            if (n < sizeof(buf)) {
                fclose(in);
                in = nullptr;
                stream.push(Writer(F_END).b);
            }
        }
    }

    void onMessage(const Blob& msg) {
        Reader r(msg.data(), msg.size());
        uint8_t type = r.u8();
        std::lock_guard<std::mutex> lock(m);
        if (type == F_LIST) sendListing(widen(r.rest()));
        else if (type == F_ENTRY) {
            DirEntry e;
            e.dir = r.u8() != 0;
            e.size = r.u64();
            e.name = widen(r.rest());
            if (listing.size() < 6000) listing.push_back(e);
        } else if (type == F_LISTEND) {
            if (onListing) onListing(widen(r.rest()), listing);
            listing.clear();
        } else if (type == F_GET) queue.push_back({ COPY, widen(r.rest()), L"" });
        else if (type == F_SCAN && controlled) queue.push_back({ SCAN, widen(r.rest()), L"" });
        else if (type == F_PULL && controlled) {
            uint16_t len = r.u16();
            std::string rest = r.rest();
            if (len <= rest.size()) queue.push_back({ SYNC, widen(rest.substr(0, len)), widen(rest.substr(len)) });
        } else if (type == F_DELETE && controlled) {
            SyncFile f;
            f.size = r.u64();
            f.time = r.u64();
            size_t rootLength = r.u16();
            queue.push_back({ REMOVE, widen(r.rest()), L"", f, rootLength });
        } else if (type == F_STAT && scanning) {
            SyncFile f;
            f.size = r.u64();
            f.time = r.u64();
            f.name = widen(r.rest());
            scanActivity = nowMs();
            if (safeRelative(f.name) && remoteTree.size() < SYNC_LIMIT) remoteTree[lower(f.name)] = f;
        } else if (type == F_SCANEND && scanning) {
            scanning = false;
            // after changes, check again soon to record the result
            nextScan = nowMs() + (reconcile(r.u8() != 0) ? 1000 : 5000);
        } else if (type == F_PUT) {
            uint64_t size = r.u64(), time = r.u64();
            beginSync(size, time, widen(r.rest()));
        } else if (type == F_BEGIN) {
            uint64_t size = r.u64();
            uint16_t len = r.u16();
            std::string rest = r.rest();
            if (len <= rest.size()) beginReceive(size, widen(rest.substr(0, len)), widen(rest.substr(len)));
        } else if (type == F_DATA && out) {
            if (fwrite(r.p, 1, r.n, out) != r.n) {
                abortReceive();
                error(L"disk full while writing " + outName);
                return;
            }
            outDone += r.n;
            report(L"Receiving " + outName + L" " + percent(outDone, outTotal));
        } else if (type == F_END && out) {
            bool ok = fclose(out) == 0 && outDone == outTotal;
            out = nullptr;
            if (ok && (outTime ? replaceFile(tempPath, outPath, outTime) : MoveFileW(tempPath.c_str(), outPath.c_str()) != 0)) {
                report(L"Received: " + outPath, true);
                logLine("file received: %s (%llu bytes)", narrow(outPath).c_str(), outDone);
                stream.push(Writer(F_DONE).str(narrow(outName)).b);
            } else {
                DeleteFileW(tempPath.c_str());
                error(L"incomplete file: " + outName);
            }
        } else if (type == F_DONE) report(L"Sent: " + widen(r.rest()), true);
        else if (type == F_ERROR) report(L"Error on the other side: " + widen(r.rest()), true);
    }
};

// Text copied on one side shows up on the other.
struct ClipboardSync {
    std::mutex m;
    std::wstring current;
    std::string incoming;
    HWND owner = nullptr;  // window that owns the clipboard

    void localChanged(HWND hwnd, Reliable& ctrl) {
        if (!IsClipboardFormatAvailable(CF_UNICODETEXT) || !OpenClipboard(hwnd)) return;
        std::wstring text;
        HANDLE h = GetClipboardData(CF_UNICODETEXT);
        if (h) {
            const wchar_t* p = (const wchar_t*)GlobalLock(h);
            if (p) text.assign(p, wcsnlen(p, GlobalSize(h) / 2));
            GlobalUnlock(h);
        }
        CloseClipboard();
        std::lock_guard<std::mutex> lock(m);
        if (text.empty() || text == current || text.size() > 200000) return;
        current = text;
        std::string s = narrow(text);
        for (size_t i = 0; i < s.size(); i += CHUNK) {
            std::string part = s.substr(i, CHUNK);
            ctrl.push(Writer(C_CLIP).u8(i + part.size() >= s.size()).str(part).b);
        }
    }
    void remote(Reader& r) {
        bool last = r.u8() != 0;
        std::wstring text;
        {
            // the lock cannot be held while opening the clipboard
            std::lock_guard<std::mutex> lock(m);
            if (incoming.size() < 1000000) incoming += r.rest();
            if (!last) return;
            text = widen(incoming);
            incoming.clear();
            if (text == current) return;
            current = text;
        }
        if (!OpenClipboard(owner)) return;
        EmptyClipboard();
        HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (text.size() + 1) * 2);
        if (h) {
            memcpy(GlobalLock(h), text.c_str(), (text.size() + 1) * 2);
            GlobalUnlock(h);
            if (!SetClipboardData(CF_UNICODETEXT, h)) GlobalFree(h);
        }
        CloseClipboard();
    }
};

struct Link {
    Channel ch;
    Reliable ctrl{ 0 }, file{ 1 };
    FileTransfer files{ file };
    std::atomic<double> rtt{ 60 };
    double lastPing = 0;
    std::function<void(const Blob&)> onCtrl;

    Link(UdpSocket* s, const Blob& txKey, const Blob& rxKey) : ch(s, txKey, rxKey) {}

    // Handles ping and reliable streams. Returns false when the type belongs to another layer.
    bool common(uint8_t type, Reader r, const sockaddr_in6& from) {
        if (type == P_PING) {
            uint64_t t = r.u64();
            ch.sendTo(Writer(P_PONG).u64(t).b, from);
        } else if (type == P_PONG) {
            double sample = nowMs() - r.u64() / 1000.0;
            if (sample >= 0 && sample < 5000) rtt = rtt * 0.8 + sample * 0.2;
        } else if (type == P_REL) {
            uint8_t id = r.u8();
            uint32_t seq = r.u32();
            if (!r.ok) return true;
            if (id == 0) ctrl.onData(seq, r.rest(), [this](const Blob& b) { if (onCtrl && !b.empty()) onCtrl(b); });
            else file.onData(seq, r.rest(), [this](const Blob& b) { files.onMessage(b); });
        } else if (type == P_ACK) {
            uint8_t id = r.u8();
            uint32_t upTo = r.u32();
            uint64_t bits = r.u64();
            if (r.ok) (id == 0 ? ctrl : file).onAck(upTo, bits);
        } else return false;
        return true;
    }
    static Blob ping() { return Writer(P_PING).u64((uint64_t)(nowMs() * 1000)).b; }

    void tick() {
        if (nowMs() - lastPing > 500) {
            lastPing = nowMs();
            ch.send(ping());
        }
        files.tick();
        ctrl.tick(ch, rtt);
        file.tick(ch, rtt);
    }
};

// Keys of both directions and the key derived from the password, from the ECDH secret.
struct SessionKeys {
    Blob c2h, h2c, pass;
    SessionKeys(const Blob& secret, const std::string& id, const std::string& sid,
                const std::string& viewerPub, const std::string& hostPub, const std::string& password) {
        Blob t = sha256("ra1|" + id + "|" + sid + "|" + viewerPub + "|" + hostPub);
        std::string ts((char*)t.data(), t.size());
        c2h = hmac256(secret, "c2h" + ts);
        h2c = hmac256(secret, "h2c" + ts);
        pass = passwordKey(password, t);
    }
};
