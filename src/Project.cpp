#include "Project.h"

#include <commdlg.h>
#include <shobjidl.h>

#include <algorithm>
#include <atomic>
#include <thread>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "Media.h"

namespace fs = std::filesystem;

namespace Project {

static const char* kMagic = "SimpleVideoEditor";
static constexpr int kVersion = 1;

bool save(const std::wstring& path, const ProjectData& p, std::string& err) {
    // grava num arquivo temporário e troca no fim, para nunca corromper o projeto anterior
    fs::path final(path), tmp(path + L".tmp");
    {
        std::ofstream f(tmp, std::ios::binary);
        if (!f) {
            err = "Não foi possível criar o arquivo do projeto.";
            return false;
        }
        f.precision(17);
        f << kMagic << " " << kVersion << "\n";
        f << "size " << p.width << " " << p.height << "\n";
        f << "fps " << p.fpsNum << " " << p.fpsDen << "\n";
        f << "rotation " << p.rotation << "\n";
        f << "gain " << p.gainDb << "\n";
        f << "adjust " << p.adjust.exposure << " " << p.adjust.contrast << " " << p.adjust.shadows << " "
          << p.adjust.highlights << "\n";
        f << "color " << p.adjust.saturation << " " << p.adjust.temperature << " " << p.adjust.tint << "\n";
        if (!p.lutPath.empty()) f << "lut " << Media::toUtf8(p.lutPath) << "\n";
        f << "playhead " << p.playhead << "\n";
        f << "view " << p.viewStart << " " << p.ticksPerPixel << "\n";
        f << "output " << p.outputName << "\n";
        for (const auto& s : p.sources) f << "source " << Media::toUtf8(s) << "\n";
        for (const Clip& c : p.video.clips) f << "vclip " << c.src << " " << c.start << " " << c.in << " " << c.len << "\n";
        for (const Clip& c : p.audio.clips) f << "aclip " << c.src << " " << c.start << " " << c.in << " " << c.len << "\n";
        if (!f) {
            err = "Erro ao escrever o projeto (disco cheio?).";
            return false;
        }
    }
    std::error_code ec;
    fs::rename(tmp, final, ec);
    if (ec) {
        fs::remove(tmp, ec);
        err = "Não foi possível substituir o arquivo do projeto.";
        return false;
    }
    return true;
}

bool load(const std::wstring& path, ProjectData& p, std::string& err) {
    std::ifstream f(fs::path(path), std::ios::binary);
    if (!f) {
        err = "Não foi possível abrir o arquivo.";
        return false;
    }
    std::string line;
    if (!std::getline(f, line) || line.rfind(kMagic, 0) != 0) {
        err = "Este arquivo não é um projeto do Simple Video Editor.";
        return false;
    }
    p = ProjectData{};
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        size_t sp = line.find(' ');
        if (sp == std::string::npos) continue;
        const std::string key = line.substr(0, sp), rest = line.substr(sp + 1);
        std::istringstream in(rest);
        if (key == "size") in >> p.width >> p.height;
        else if (key == "fps") in >> p.fpsNum >> p.fpsDen;
        else if (key == "rotation") in >> p.rotation;
        else if (key == "gain") in >> p.gainDb;
        else if (key == "adjust") in >> p.adjust.exposure >> p.adjust.contrast >> p.adjust.shadows >> p.adjust.highlights;
        else if (key == "color") in >> p.adjust.saturation >> p.adjust.temperature >> p.adjust.tint;
        else if (key == "lut") p.lutPath = Media::fromUtf8(rest);
        else if (key == "playhead") in >> p.playhead;
        else if (key == "view") in >> p.viewStart >> p.ticksPerPixel;
        else if (key == "output") p.outputName = rest;
        else if (key == "source") p.sources.push_back(Media::fromUtf8(rest));
        else if (key == "vclip" || key == "aclip") {
            Clip c;
            in >> c.src >> c.start >> c.in >> c.len;
            if (!in || c.src < 0 || c.len <= 0) continue;
            (key == "vclip" ? p.video : p.audio).clips.push_back(c);
        }
    }
    const int ns = (int)p.sources.size();
    for (Lane* l : {&p.video, &p.audio}) {
        l->clips.erase(std::remove_if(l->clips.begin(), l->clips.end(), [&](const Clip& c) { return c.src >= ns; }),
                       l->clips.end());
        TL::sort(*l);
    }
    p.rotation = ((p.rotation / 90 * 90) % 360 + 360) % 360;
    if (p.fpsNum <= 0 || p.fpsDen <= 0) p.fpsNum = 30, p.fpsDen = 1;
    return true;
}

// A janela de pastas (IFileOpenDialog) precisa de COM em modo STA; a thread principal já está em modo MTA
// (o miniaudio inicializa assim), e nela a janela trava. Por isso ela roda numa thread própria, e a thread
// principal continua tratando as mensagens da janela do app enquanto espera.
std::wstring folderDialog(HWND owner, const wchar_t* title, const std::wstring& start) {
    std::wstring result;
    std::atomic<bool> done{false};
    const std::wstring t = title ? title : L"";
    std::thread th([&] {
        if (SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE))) {
            IFileOpenDialog* dlg = nullptr;
            if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)))) {
                DWORD opts = 0;
                dlg->GetOptions(&opts);
                dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
                if (!t.empty()) dlg->SetTitle(t.c_str());
                if (!start.empty()) {
                    IShellItem* si = nullptr;
                    if (SUCCEEDED(SHCreateItemFromParsingName(start.c_str(), nullptr, IID_PPV_ARGS(&si)))) {
                        dlg->SetFolder(si);
                        si->Release();
                    }
                }
                if (SUCCEEDED(dlg->Show(owner))) {
                    IShellItem* item = nullptr;
                    if (SUCCEEDED(dlg->GetResult(&item))) {
                        PWSTR p = nullptr;
                        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &p))) {
                            result = p;
                            CoTaskMemFree(p);
                        }
                        item->Release();
                    }
                }
                dlg->Release();
            }
            CoUninitialize();
        }
        done = true;
    });
    while (!done) {  // mantém a janela do app respondendo (a janela de pastas manda mensagens para ela)
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 30, QS_ALLINPUT);
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                PostQuitMessage((int)msg.wParam);
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    th.join();
    return result;
}

std::wstring openDialog(HWND owner, const std::wstring& filter, const wchar_t* title) {
    wchar_t buf[MAX_PATH * 4] = L"";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = filter.c_str();
    ofn.lpstrFile = buf;
    ofn.nMaxFile = (DWORD)std::size(buf);
    ofn.lpstrTitle = title;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER | OFN_NOCHANGEDIR;
    return GetOpenFileNameW(&ofn) ? std::wstring(buf) : std::wstring();
}

std::vector<std::wstring> openMultiDialog(HWND owner, const std::wstring& filter, const wchar_t* title) {
    std::vector<wchar_t> buf(65536, L'\0');
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = filter.c_str();
    ofn.lpstrFile = buf.data();
    ofn.nMaxFile = (DWORD)buf.size();
    ofn.lpstrTitle = title;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER | OFN_NOCHANGEDIR | OFN_ALLOWMULTISELECT;
    std::vector<std::wstring> out;
    if (!GetOpenFileNameW(&ofn)) return out;
    // vários arquivos: "pasta\0arq1\0arq2\0\0"; um só: "caminho completo\0\0"
    std::wstring first(buf.data());
    const wchar_t* p = buf.data() + first.size() + 1;
    if (!*p) {
        out.push_back(first);
        return out;
    }
    while (*p) {
        std::wstring name(p);
        out.push_back((fs::path(first) / name).wstring());
        p += name.size() + 1;
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::wstring saveDialog(HWND owner, const std::wstring& filter, const wchar_t* defExt, const std::wstring& initialName) {
    wchar_t buf[MAX_PATH * 4] = L"";
    wcsncpy_s(buf, initialName.c_str(), _TRUNCATE);
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = filter.c_str();
    ofn.nFilterIndex = 1;
    ofn.lpstrFile = buf;
    ofn.nMaxFile = (DWORD)std::size(buf);
    ofn.lpstrDefExt = defExt;
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_EXPLORER | OFN_NOCHANGEDIR;
    if (!GetSaveFileNameW(&ofn)) return {};
    return buf;
}

std::wstring mediaFilter() {
    auto join = [](const std::vector<std::wstring>& v) {
        std::wstring s;
        for (auto& e : v) s += (s.empty() ? L"*." : L";*.") + e;
        return s;
    };
    const std::wstring vids = join(Media::videoExtensions()), auds = join(Media::audioExtensions());
    std::wstring f;
    f += L"Vídeos e áudios";
    f.push_back(0);
    f += vids + L";" + auds;
    f.push_back(0);
    f += L"Vídeos";
    f.push_back(0);
    f += vids;
    f.push_back(0);
    f += L"Áudios";
    f.push_back(0);
    f += auds;
    f.push_back(0);
    f += L"Todos os arquivos (*.*)";
    f.push_back(0);
    f += L"*.*";
    f.push_back(0);
    f.push_back(0);
    return f;
}

}  // namespace Project
