// mchose_audio.cpp
// MCHOSE V9 Pro - alternancia automatica da saida de audio padrao do Windows (Win32 API nativo).
//
// Compilar (MinGW-w64 / g++):
//   g++ -O2 -municode -mwindows mchose_audio.cpp -o mchose_audio.exe -lsetupapi -lhid -lole32 -luuid
//
// Compilar (MSVC - x64 Native Tools Command Prompt):
//   cl /O2 /EHsc /DUNICODE /D_UNICODE mchose_audio.cpp /link /SUBSYSTEM:WINDOWS setupapi.lib hid.lib ole32.lib uuid.lib user32.lib
//
// Observacao:
//   - Nao altera firmware, EQ, volume, RGB, microfone, Registro ou drivers.
//   - Nao precisa de administrador.
//   - O M HUB deve permanecer fechado.
//   - Usa Mutex global de sessao para evitar duas copias rodando ao mesmo tempo.

#define UNICODE
#define _UNICODE
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <setupapi.h>
#include <hidsdi.h>
#include <hidpi.h>
#include <mmdeviceapi.h>
#include <functiondiscoverykeys_devpkey.h>
#include <propsys.h>

#include <cwctype>
#include <string>
#include <vector>

// ---------------------------------------------------------------------------
// Configuracao (equivalente ao script PowerShell)
// ---------------------------------------------------------------------------
static const wchar_t* kHeadsetName      = L"Alto-falantes (MCHOSE V9 PRO)";
static const wchar_t* kSpeakerName      = L"Alto-falantes (High Definition Audio Device)";
static const DWORD    kIntervalMs       = 2000;   // IntervaloSegundos = 2
static const int      kConfirmacoes     = 2;      // Leituras consecutivas para confirmar
static const int      kMaxTentativas    = 3;      // Tentativas por mudanca de estado
static const DWORD    kAtrasoRetryMs[2] = { 10000, 30000 }; // 10 s e 30 s
static const DWORD    kHidTimeoutMs     = 800;

// ---------------------------------------------------------------------------
// COM: IPolicyConfig (vtable completa, 12 metodos apos IUnknown)
// ---------------------------------------------------------------------------
static const CLSID CLSID_PolicyConfigClient =
    { 0x870af99c, 0x171d, 0x4f9e, { 0xaf, 0x0d, 0xe6, 0x3d, 0xf4, 0x0c, 0x2b, 0xc9 } };

static const IID IID_IPolicyConfig =
    { 0xf8679f50, 0x850a, 0x41cf, { 0x9c, 0x72, 0x43, 0x0f, 0x29, 0x02, 0x90, 0xc8 } };

struct IPolicyConfig : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetMixFormat(PCWSTR, WAVEFORMATEX**) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetDeviceFormat(PCWSTR, INT, WAVEFORMATEX**) = 0;
    virtual HRESULT STDMETHODCALLTYPE ResetDeviceFormat(PCWSTR) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDeviceFormat(PCWSTR, WAVEFORMATEX*, WAVEFORMATEX*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetProcessingPeriod(PCWSTR, INT, LONGLONG*, LONGLONG*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetProcessingPeriod(PCWSTR, LONGLONG*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetShareMode(PCWSTR, void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetShareMode(PCWSTR, void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetPropertyValue(PCWSTR, const PROPERTYKEY&, PROPVARIANT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetPropertyValue(PCWSTR, const PROPERTYKEY&, PROPVARIANT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDefaultEndpoint(PCWSTR deviceId, ERole role) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetEndpointVisibility(PCWSTR, INT) = 0;
};

// ---------------------------------------------------------------------------
// Utilitarios
// ---------------------------------------------------------------------------
static std::wstring ToLower(std::wstring s) {
    for (wchar_t& ch : s) {
        ch = static_cast<wchar_t>(towlower(ch));
    }
    return s;
}

// ---------------------------------------------------------------------------
// Core Audio: localiza ID do endpoint ativo pelo FriendlyName
// ---------------------------------------------------------------------------
static bool FindEndpointIdByFriendlyName(const wchar_t* targetName, std::wstring& outId) {
    outId.clear();
    IMMDeviceEnumerator* enumerator = nullptr;
    HRESULT hr = CoCreateInstance(
        __uuidof(MMDeviceEnumerator),
        nullptr,
        CLSCTX_ALL,
        __uuidof(IMMDeviceEnumerator),
        reinterpret_cast<void**>(&enumerator));
    if (FAILED(hr) || !enumerator) return false;

    IMMDeviceCollection* collection = nullptr;
    hr = enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &collection);
    if (FAILED(hr) || !collection) {
        enumerator->Release();
        return false;
    }

    UINT count = 0;
    collection->GetCount(&count);
    bool found = false;

    for (UINT i = 0; i < count; ++i) {
        IMMDevice* dev = nullptr;
        if (FAILED(collection->Item(i, &dev)) || !dev) continue;

        IPropertyStore* props = nullptr;
        if (SUCCEEDED(dev->OpenPropertyStore(STGM_READ, &props)) && props) {
            PROPVARIANT var;
            PropVariantInit(&var);
            if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &var)) &&
                var.vt == VT_LPWSTR && var.pwszVal != nullptr) {
                if (wcscmp(var.pwszVal, targetName) == 0) {
                    LPWSTR id = nullptr;
                    if (SUCCEEDED(dev->GetId(&id)) && id) {
                        outId = id;
                        CoTaskMemFree(id);
                        found = true;
                    }
                }
            }
            PropVariantClear(&var);
            props->Release();
        }

        dev->Release();
        if (found) break;
    }

    collection->Release();
    enumerator->Release();
    return found;
}

// Verifica se o endpoint ja e o padrao nos tres papeis (Console, Multimedia, Communications)
static bool IsAlreadyDefaultAllRoles(const std::wstring& endpointId) {
    IMMDeviceEnumerator* enumerator = nullptr;
    HRESULT hr = CoCreateInstance(
        __uuidof(MMDeviceEnumerator),
        nullptr,
        CLSCTX_ALL,
        __uuidof(IMMDeviceEnumerator),
        reinterpret_cast<void**>(&enumerator));
    if (FAILED(hr) || !enumerator) return false;

    const ERole roles[3] = { eConsole, eMultimedia, eCommunications };
    bool allMatch = true;

    for (ERole r : roles) {
        IMMDevice* dev = nullptr;
        if (FAILED(enumerator->GetDefaultAudioEndpoint(eRender, r, &dev)) || !dev) {
            allMatch = false;
            break;
        }
        LPWSTR curId = nullptr;
        if (SUCCEEDED(dev->GetId(&curId)) && curId) {
            if (endpointId != curId) allMatch = false;
            CoTaskMemFree(curId);
        } else {
            allMatch = false;
        }
        dev->Release();
        if (!allMatch) break;
    }

    enumerator->Release();
    return allMatch;
}

// Define o endpoint como padrao nos tres papeis via IPolicyConfig
static bool SetDefaultAllRoles(const std::wstring& endpointId) {
    IPolicyConfig* policy = nullptr;
    HRESULT hr = CoCreateInstance(
        CLSID_PolicyConfigClient,
        nullptr,
        CLSCTX_ALL,
        IID_IPolicyConfig,
        reinterpret_cast<void**>(&policy));
    if (FAILED(hr) || !policy) return false;

    const ERole roles[3] = { eConsole, eMultimedia, eCommunications };
    bool ok = true;
    for (ERole r : roles) {
        if (FAILED(policy->SetDefaultEndpoint(endpointId.c_str(), r))) {
            ok = false;
            break;
        }
    }
    policy->Release();
    if (!ok) return false;

    // Confirmacao rapida por leitura de volta
    for (int attempt = 0; attempt < 3; ++attempt) {
        if (IsAlreadyDefaultAllRoles(endpointId)) return true;
        Sleep(250);
    }
    return false;
}

// Aplica a troca para HEADSET (true) ou SPEAKERS (false)
static bool ApplyAudioSwitch(bool toHeadset) {
    const wchar_t* targetName = toHeadset ? kHeadsetName : kSpeakerName;
    std::wstring epId;
    if (!FindEndpointIdByFriendlyName(targetName, epId)) {
        return false;
    }
    if (IsAlreadyDefaultAllRoles(epId)) {
        return true;
    }
    return SetDefaultAllRoles(epId);
}

// ---------------------------------------------------------------------------
// HID: consulta estado real do MCHOSE V9 Pro (relatorio 55 65 01)
// Retorno:
//   1  = ONLINE (0x02, 0x03 ou 0x04) -> HEADSET
//   0  = OFFLINE / STANDBY (0x1A) / SEM_RESPOSTA / DONGLE_NAO_ENCONTRADO -> SPEAKERS
//  -1  = Erro ou estado desconhecido -> NAO troca a saida
// ---------------------------------------------------------------------------
static bool FindDongleHidPath(std::wstring& outPath) {
    outPath.clear();
    GUID hidGuid;
    HidD_GetHidGuid(&hidGuid);

    HDEVINFO set = SetupDiGetClassDevs(
        &hidGuid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE) return false;

    SP_DEVICE_INTERFACE_DATA ifData = {};
    ifData.cbSize = sizeof(SP_DEVICE_INTERFACE_DATA);

    for (DWORD i = 0; SetupDiEnumDeviceInterfaces(set, nullptr, &hidGuid, i, &ifData); ++i) {
        DWORD needed = 0;
        SetupDiGetDeviceInterfaceDetail(set, &ifData, nullptr, 0, &needed, nullptr);
        if (needed == 0) continue;

        std::vector<BYTE> buf(needed);
        auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA*>(buf.data());
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA);

        if (!SetupDiGetDeviceInterfaceDetail(set, &ifData, detail, needed, nullptr, nullptr)) {
            continue;
        }

        std::wstring low = ToLower(detail->DevicePath);
        if (low.find(L"vid_291d&pid_385d") != std::wstring::npos &&
            low.find(L"mi_00") != std::wstring::npos &&
            low.find(L"col05") != std::wstring::npos) {
            outPath = detail->DevicePath;
            break;
        }
    }

    SetupDiDestroyDeviceInfoList(set);
    return !outPath.empty();
}

static int ProbeHidState() {
    std::wstring path;
    if (!FindDongleHidPath(path)) {
        return 0; // DONGLE_NAO_ENCONTRADO -> SPEAKERS
    }

    HANDLE h = CreateFile(
        path.c_str(),
        GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr,
        OPEN_EXISTING,
        FILE_FLAG_OVERLAPPED,
        nullptr);
    if (h == INVALID_HANDLE_VALUE) return -1;

    PHIDP_PREPARSED_DATA ppd = nullptr;
    HIDP_CAPS caps = {};
    bool capsOk = HidD_GetPreparsedData(h, &ppd) &&
                  HidP_GetCaps(ppd, &caps) == HIDP_STATUS_SUCCESS &&
                  caps.UsagePage == 0xFF90 &&
                  caps.Usage == 0x0001 &&
                  caps.InputReportByteLength == 64 &&
                  caps.OutputReportByteLength == 64;
    if (ppd) HidD_FreePreparsedData(ppd);
    if (!capsOk) {
        CloseHandle(h);
        return -1;
    }

    HidD_FlushQueue(h);

    BYTE req[64] = { 0 };
    req[0] = 0x55;
    req[1] = 0x65;
    req[2] = 0x01;

    // Envio assincrono com timeout
    OVERLAPPED ovW = {};
    ovW.hEvent = CreateEvent(nullptr, TRUE, FALSE, nullptr);
    if (!ovW.hEvent) {
        CloseHandle(h);
        return -1;
    }

    DWORD written = 0;
    BOOL wOk = WriteFile(h, req, sizeof(req), &written, &ovW);
    if (!wOk) {
        if (GetLastError() != ERROR_IO_PENDING ||
            WaitForSingleObject(ovW.hEvent, kHidTimeoutMs) != WAIT_OBJECT_0 ||
            !GetOverlappedResult(h, &ovW, &written, FALSE)) {
            CancelIo(h);
            CloseHandle(ovW.hEvent);
            CloseHandle(h);
            return -1;
        }
    }
    CloseHandle(ovW.hEvent);

    // Leitura assincrona com timeout
    BYTE rep[64] = { 0 };
    OVERLAPPED ovR = {};
    ovR.hEvent = CreateEvent(nullptr, TRUE, FALSE, nullptr);
    if (!ovR.hEvent) {
        CloseHandle(h);
        return -1;
    }

    DWORD readBytes = 0;
    BOOL rOk = ReadFile(h, rep, sizeof(rep), &readBytes, &ovR);
    if (!rOk) {
        if (GetLastError() != ERROR_IO_PENDING) {
            CloseHandle(ovR.hEvent);
            CloseHandle(h);
            return -1;
        }
        DWORD waitRes = WaitForSingleObject(ovR.hEvent, kHidTimeoutMs);
        if (waitRes == WAIT_TIMEOUT) {
            CancelIo(h);
            CloseHandle(ovR.hEvent);
            CloseHandle(h);
            return 0; // SEM_RESPOSTA_TIMEOUT -> SPEAKERS
        }
        if (waitRes != WAIT_OBJECT_0 || !GetOverlappedResult(h, &ovR, &readBytes, FALSE)) {
            CancelIo(h);
            CloseHandle(ovR.hEvent);
            CloseHandle(h);
            return -1;
        }
    }
    CloseHandle(ovR.hEvent);
    CloseHandle(h);

    if (readBytes < 4 || rep[0] != 0x55 || rep[1] != 0x65) return -1;
    if (rep[3] == 0x1A) return 0; // STANDBY
    if (rep[3] == 0x02 || rep[3] == 0x03 || rep[3] == 0x04) return 1; // ONLINE
    return -1; // ESTADO_DESCONHECIDO
}

// ---------------------------------------------------------------------------
// Ponto de entrada (Win32 sem janela de console quando compilado com -mwindows)
// ---------------------------------------------------------------------------
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    // Evita instancias duplicadas na mesma sessao do usuario
    HANDLE hMutex = CreateMutexW(nullptr, TRUE, L"Local\\MCHOSE_V9Pro_AudioAuto_Mutex");
    if (!hMutex || GetLastError() == ERROR_ALREADY_EXISTS) {
        if (hMutex) CloseHandle(hMutex);
        return 0;
    }

    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {
        CloseHandle(hMutex);
        return 1;
    }

    int applied   = -1; // -1 = indefinido, 0 = SPEAKERS, 1 = HEADSET
    int candidate = -1;
    int count     = 0;

    int       retryFor  = -1;
    int       failCount = 0;
    bool      giveUp    = false;
    ULONGLONG nextTryMs = 0;

    while (true) {
        int desired = ProbeHidState();

        if (desired == -1) {
            // Erro ou estado desconhecido: mantem a saida atual
            candidate = -1;
            count = 0;
        } else {
            if (desired == candidate) {
                ++count;
            } else {
                candidate = desired;
                count = 1;
            }

            if (desired != applied) {
                if (count >= kConfirmacoes) {
                    if (retryFor != desired) {
                        retryFor  = desired;
                        failCount = 0;
                        giveUp    = false;
                        nextTryMs = 0;
                    }

                    ULONGLONG now = GetTickCount64();
                    if (!giveUp && now >= nextTryMs) {
                        if (ApplyAudioSwitch(desired == 1)) {
                            applied   = desired;
                            retryFor  = -1;
                            failCount = 0;
                            giveUp    = false;
                        } else {
                            ++failCount;
                            if (failCount >= kMaxTentativas) {
                                giveUp = true;
                            } else {
                                int idx = (failCount - 1 < 2) ? (failCount - 1) : 1;
                                nextTryMs = now + kAtrasoRetryMs[idx];
                            }
                        }
                    }
                }
            } else {
                retryFor  = -1;
                failCount = 0;
                giveUp    = false;
            }
        }

        Sleep(kIntervalMs);
    }

    CoUninitialize();
    CloseHandle(hMutex);
    return 0;
}
