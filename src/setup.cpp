#include "setup.h"

#include "util.h"

#include <imagehlp.h>
#include <shellapi.h>
#include <shlobj.h>
#include <softpub.h>
#include <wincrypt.h>
#include <wintrust.h>

#include <algorithm>
#include <fstream>
#include <thread>
#include <vector>

namespace {

constexpr wchar_t SUBJECT[] = L"CN=Hazmap Native Local Signing";
constexpr wchar_t SUBJECT_TEXT[] = L"Hazmap Native Local Signing";
constexpr wchar_t TOP_FOLDER[] = L"Hazmap Native";
constexpr wchar_t PLAIN_FOLDER[] = L"Hazmap";
constexpr wchar_t EXE_NAME[] = L"Hazmap.exe";
constexpr wchar_t INSTALLER_NAME[] = L"HazmapInstaller.exe";
constexpr wchar_t SHORTCUT_NAME[] = L"Hazmap.lnk";
constexpr wchar_t UNINSTALL_KEY[] = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Hazmap";
constexpr wchar_t RUN_KEY[] = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t HOST_CLASS[] = L"HazmapNativeHost";
constexpr int EMBEDDED_HAZMAP = 106;
constexpr wchar_t PROVIDER[] = MS_ENH_RSA_AES_PROV_W;
const wchar_t* const STORES[] = {L"Root", L"TrustedPublisher"};

struct SignerFileInfo {
    DWORD cbSize;
    LPCWSTR pwszFileName;
    HANDLE hFile;
};
struct SignerSubjectInfo {
    DWORD cbSize;
    DWORD* pdwIndex;
    DWORD dwSubjectChoice;
    SignerFileInfo* pSignerFileInfo;
};
struct SignerCertStoreInfo {
    DWORD cbSize;
    PCCERT_CONTEXT pSigningCert;
    DWORD dwCertPolicy;
    HCERTSTORE hCertStore;
};
struct SignerCert {
    DWORD cbSize;
    DWORD dwCertChoice;
    SignerCertStoreInfo* pCertStoreInfo;
    HWND hwnd;
};
struct SignerSignatureInfo {
    DWORD cbSize;
    ALG_ID algidHash;
    DWORD dwAttrChoice;
    void* pAttrAuthcode;
    PCRYPT_ATTRIBUTES psAuthenticated;
    PCRYPT_ATTRIBUTES psUnauthenticated;
};
struct SignerProviderInfo {
    DWORD cbSize;
    LPCWSTR pwszProviderName;
    DWORD dwProviderType;
    DWORD dwKeySpec;
    DWORD dwPvkChoice;
    LPWSTR pwszKeyContainer;
};
using SignerSignExFn = HRESULT(WINAPI*)(DWORD, SignerSubjectInfo*, SignerCert*, SignerSignatureInfo*, SignerProviderInfo*, LPCWSTR, PCRYPT_ATTRIBUTES, LPVOID, void**);
using SignerFreeFn = HRESULT(WINAPI*)(void*);

HRESULT lastError() {
    return HRESULT_FROM_WIN32(GetLastError());
}

std::filesystem::path knownFolder(REFKNOWNFOLDERID id) {
    PWSTR raw = nullptr;
    std::filesystem::path path;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &raw))) path = raw;
    CoTaskMemFree(raw);
    return path;
}

std::filesystem::path selfPath() {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    return path;
}

std::filesystem::path topFolder() {
    return knownFolder(FOLDERID_ProgramFiles) / TOP_FOLDER;
}

std::filesystem::path plainFolder() {
    return knownFolder(FOLDERID_UserProgramFiles) / PLAIN_FOLDER;
}

std::filesystem::path shortcutPath() {
    return knownFolder(FOLDERID_Programs) / SHORTCUT_NAME;
}

bool present(const std::filesystem::path& path) {
    std::error_code error;
    return std::filesystem::exists(path, error);
}

bool samePath(const std::filesystem::path& a, const std::filesystem::path& b) {
    std::error_code error;
    return std::filesystem::equivalent(a, b, error);
}

bool deleteWithRetry(const std::filesystem::path& file) {
    for (int attempt = 0; attempt < 60; ++attempt) {
        if (DeleteFileW(file.c_str()) || GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND) return true;
        Sleep(250);
    }
    return false;
}

bool removeFolder(const std::filesystem::path& folder) {
    for (int attempt = 0; attempt < 60; ++attempt) {
        std::error_code error;
        std::filesystem::remove_all(folder, error);
        if (!present(folder)) return true;
        Sleep(250);
    }
    return false;
}

struct Key {
    HCRYPTPROV provider = 0;
    std::wstring container;

    HRESULT make() {
        GUID id;
        CoCreateGuid(&id);
        wchar_t text[64];
        StringFromGUID2(id, text, 64);
        container = std::wstring(L"Hazmap Native ") + text;
        if (!CryptAcquireContextW(&provider, container.c_str(), PROVIDER, PROV_RSA_AES, CRYPT_NEWKEYSET | CRYPT_SILENT)) return lastError();
        HCRYPTKEY key = 0;
        if (!CryptGenKey(provider, AT_SIGNATURE, 2048u << 16, &key)) return lastError();
        CryptDestroyKey(key);
        return S_OK;
    }

    bool drop() {
        if (provider) CryptReleaseContext(provider, 0);
        provider = 0;
        if (container.empty()) return true;
        HCRYPTPROV gone = 0;
        const bool ok = CryptAcquireContextW(&gone, container.c_str(), PROVIDER, PROV_RSA_AES, CRYPT_DELETEKEYSET | CRYPT_SILENT) != FALSE;
        container.clear();
        return ok;
    }

    ~Key() { drop(); }
};

FILETIME shifted(double days) {
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    ULARGE_INTEGER value{now.dwLowDateTime, now.dwHighDateTime};
    value.QuadPart = static_cast<ULONGLONG>(static_cast<LONGLONG>(value.QuadPart) + static_cast<LONGLONG>(days * 864000000000.0));
    return {value.LowPart, value.HighPart};
}

HRESULT makeCertificate(Key& key, PCCERT_CONTEXT& certificate) {
    DWORD nameSize = 0;
    if (!CertStrToNameW(X509_ASN_ENCODING, SUBJECT, CERT_X500_NAME_STR, nullptr, nullptr, &nameSize, nullptr)) return lastError();
    Bytes name(nameSize);
    if (!CertStrToNameW(X509_ASN_ENCODING, SUBJECT, CERT_X500_NAME_STR, nullptr, name.data(), &nameSize, nullptr)) return lastError();
    CERT_NAME_BLOB subject{nameSize, name.data()};

    LPSTR usages[] = {const_cast<LPSTR>(szOID_PKIX_KP_CODE_SIGNING)};
    CERT_ENHKEY_USAGE codeSigning{1, usages};
    BYTE* ekuBytes = nullptr;
    DWORD ekuSize = 0;
    if (!CryptEncodeObjectEx(X509_ASN_ENCODING, X509_ENHANCED_KEY_USAGE, &codeSigning, CRYPT_ENCODE_ALLOC_FLAG, nullptr, &ekuBytes, &ekuSize)) return lastError();
    BYTE usageBits = CERT_DIGITAL_SIGNATURE_KEY_USAGE;
    CRYPT_BIT_BLOB keyUsage{1, &usageBits, 0};
    BYTE* usageBytes = nullptr;
    DWORD usageSize = 0;
    if (!CryptEncodeObjectEx(X509_ASN_ENCODING, X509_KEY_USAGE, &keyUsage, CRYPT_ENCODE_ALLOC_FLAG, nullptr, &usageBytes, &usageSize)) {
        LocalFree(ekuBytes);
        return lastError();
    }
    CERT_EXTENSION list[] = {
        {const_cast<LPSTR>(szOID_ENHANCED_KEY_USAGE), FALSE, {ekuSize, ekuBytes}},
        {const_cast<LPSTR>(szOID_KEY_USAGE), TRUE, {usageSize, usageBytes}},
    };
    CERT_EXTENSIONS extensions{2, list};
    CRYPT_KEY_PROV_INFO provider{const_cast<LPWSTR>(key.container.c_str()), const_cast<LPWSTR>(PROVIDER), PROV_RSA_AES, 0, 0, nullptr, AT_SIGNATURE};
    CRYPT_ALGORITHM_IDENTIFIER algorithm{const_cast<LPSTR>(szOID_RSA_SHA256RSA), {}};
    const FILETIME startTime = shifted(-1), endTime = shifted(365.25 * 20);
    SYSTEMTIME start, end;
    FileTimeToSystemTime(&startTime, &start);
    FileTimeToSystemTime(&endTime, &end);
    certificate = CertCreateSelfSignCertificate(key.provider, &subject, 0, &provider, &algorithm, &start, &end, &extensions);
    const HRESULT result = certificate ? S_OK : lastError();
    LocalFree(ekuBytes);
    LocalFree(usageBytes);
    return result;
}

HCERTSTORE machineStore(const wchar_t* name, bool write) {
    return CertOpenStore(CERT_STORE_PROV_SYSTEM_W, 0, 0, CERT_SYSTEM_STORE_LOCAL_MACHINE | CERT_STORE_OPEN_EXISTING_FLAG | (write ? 0 : CERT_STORE_READONLY_FLAG), name);
}

HRESULT trust(PCCERT_CONTEXT certificate) {
    for (const wchar_t* name : STORES) {
        HCERTSTORE store = machineStore(name, true);
        if (!store) return lastError();
        const BOOL added = CertAddEncodedCertificateToStore(store, X509_ASN_ENCODING, certificate->pbCertEncoded, certificate->cbCertEncoded,
                                                            CERT_STORE_ADD_REPLACE_EXISTING, nullptr);
        const HRESULT result = added ? S_OK : lastError();
        CertCloseStore(store, 0);
        if (FAILED(result)) return result;
    }
    return S_OK;
}

HRESULT removeCertificates() {
    HRESULT result = S_OK;
    for (const wchar_t* name : STORES) {
        HCERTSTORE store = machineStore(name, true);
        if (!store) {
            result = lastError();
            continue;
        }
        while (PCCERT_CONTEXT found = CertFindCertificateInStore(store, X509_ASN_ENCODING, 0, CERT_FIND_SUBJECT_STR_W, SUBJECT_TEXT, nullptr)) {
            if (!CertDeleteCertificateFromStore(found)) {
                result = lastError();
                break;
            }
        }
        CertCloseStore(store, 0);
    }
    return result;
}

bool certificateInstalled() {
    HCERTSTORE store = machineStore(L"Root", false);
    if (!store) return false;
    PCCERT_CONTEXT found = CertFindCertificateInStore(store, X509_ASN_ENCODING, 0, CERT_FIND_SUBJECT_STR_W, SUBJECT_TEXT, nullptr);
    if (found) CertFreeCertificateContext(found);
    CertCloseStore(store, 0);
    return found != nullptr;
}

HRESULT sign(const std::filesystem::path& file, PCCERT_CONTEXT certificate, Key& key) {
    HMODULE library = LoadLibraryExW(L"mssign32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!library) return lastError();
    const auto signEx = reinterpret_cast<SignerSignExFn>(GetProcAddress(library, "SignerSignEx"));
    const auto release = reinterpret_cast<SignerFreeFn>(GetProcAddress(library, "SignerFreeSignerContext"));
    if (!signEx || !release) {
        FreeLibrary(library);
        return HRESULT_FROM_WIN32(ERROR_PROC_NOT_FOUND);
    }
    const std::wstring name = file.wstring();
    SignerFileInfo fileInfo{sizeof fileInfo, name.c_str(), nullptr};
    DWORD index = 0;
    SignerSubjectInfo subject{sizeof subject, &index, 1, &fileInfo};
    SignerCertStoreInfo storeInfo{sizeof storeInfo, certificate, 2, nullptr};
    SignerCert signer{sizeof signer, 2, &storeInfo, nullptr};
    SignerSignatureInfo signature{sizeof signature, CALG_SHA_256, 0, nullptr, nullptr, nullptr};
    SignerProviderInfo provider{sizeof provider, PROVIDER, PROV_RSA_AES, AT_SIGNATURE, 2, key.container.data()};
    void* context = nullptr;
    const HRESULT result = signEx(0, &subject, &signer, &signature, &provider, nullptr, nullptr, nullptr, &context);
    if (context) release(context);
    FreeLibrary(library);
    return result;
}

HRESULT verify(const std::filesystem::path& file) {
    const std::wstring name = file.wstring();
    WINTRUST_FILE_INFO fileInfo{sizeof fileInfo, name.c_str(), nullptr, nullptr};
    WINTRUST_DATA data{};
    data.cbStruct = sizeof data;
    data.dwUIChoice = WTD_UI_NONE;
    data.fdwRevocationChecks = WTD_REVOKE_NONE;
    data.dwUnionChoice = WTD_CHOICE_FILE;
    data.pFile = &fileInfo;
    data.dwStateAction = WTD_STATEACTION_VERIFY;
    GUID action = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    const LONG result = WinVerifyTrust(static_cast<HWND>(INVALID_HANDLE_VALUE), &action, &data);
    data.dwStateAction = WTD_STATEACTION_CLOSE;
    WinVerifyTrust(static_cast<HWND>(INVALID_HANDLE_VALUE), &action, &data);
    return static_cast<HRESULT>(result);
}

HRESULT stripSignature(const std::filesystem::path& file) {
    HANDLE handle = CreateFileW(file.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return lastError();
    DWORD count = 0;
    ImageEnumerateCertificates(handle, CERT_SECTION_TYPE_ANY, &count, nullptr, 0);
    HRESULT result = S_OK;
    for (DWORD i = count; i-- > 0;) {
        if (!ImageRemoveCertificate(handle, i)) result = lastError();
    }
    CloseHandle(handle);
    return result;
}

BOOL CALLBACK firstLanguage(HMODULE, LPCWSTR, LPCWSTR, WORD language, LONG_PTR found) {
    *reinterpret_cast<WORD*>(found) = language;
    return FALSE;
}

HRESULT setUiAccess(const std::filesystem::path& file, bool on) {
    std::string manifest;
    WORD language = 0;
    {
        HMODULE image = LoadLibraryExW(file.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
        if (!image) return lastError();
        HRSRC resource = FindResourceW(image, MAKEINTRESOURCEW(1), RT_MANIFEST);
        if (resource) {
            const char* raw = static_cast<const char*>(LockResource(LoadResource(image, resource)));
            manifest.assign(raw, SizeofResource(image, resource));
            EnumResourceLanguagesExW(image, RT_MANIFEST, MAKEINTRESOURCEW(1), firstLanguage, reinterpret_cast<LONG_PTR>(&language), 0, 0);
        }
        FreeLibrary(image);
    }
    bool changed = false;
    for (const char quote : {'\'', '"'}) {
        for (const char* value : {"true", "false"}) {
            const std::string from = std::string("uiAccess=") + quote + value + quote;
            const size_t at = manifest.find(from);
            if (at == std::string::npos) continue;
            manifest.replace(at, from.size(), std::string("uiAccess=") + quote + (on ? "true" : "false") + quote);
            changed = true;
        }
    }
    if (!changed) return HRESULT_FROM_WIN32(ERROR_RESOURCE_DATA_NOT_FOUND);
    const HRESULT stripped = stripSignature(file);
    if (FAILED(stripped)) return stripped;
    HRESULT result = E_FAIL;
    for (int attempt = 0; attempt < 10; ++attempt) {
        HANDLE update = BeginUpdateResourceW(file.c_str(), FALSE);
        if (update && UpdateResourceW(update, RT_MANIFEST, MAKEINTRESOURCEW(1), language, manifest.data(), static_cast<DWORD>(manifest.size())) &&
            EndUpdateResourceW(update, FALSE)) {
            return S_OK;
        }
        result = lastError();
        if (update) EndUpdateResourceW(update, TRUE);
        Sleep(200);
    }
    return result;
}

HRESULT writeHazmap(const std::filesystem::path& file) {
    HRSRC resource = FindResourceW(nullptr, MAKEINTRESOURCEW(EMBEDDED_HAZMAP), RT_RCDATA);
    if (!resource) return HRESULT_FROM_WIN32(ERROR_RESOURCE_DATA_NOT_FOUND);
    const auto* raw = static_cast<const std::uint8_t*>(LockResource(LoadResource(nullptr, resource)));
    const Bytes data(raw, raw + SizeofResource(nullptr, resource));
    std::error_code error;
    std::filesystem::create_directories(file.parent_path(), error);
    return writeFile(file, data) ? S_OK : HRESULT_FROM_WIN32(ERROR_WRITE_FAULT);
}

HRESULT placeFile(const std::filesystem::path& staging, const std::filesystem::path& target) {
    if (!deleteWithRetry(target)) return lastError();
    return MoveFileExW(staging.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING) ? S_OK : lastError();
}

void forgetPendingDeletes(const std::filesystem::path& folder) {
    constexpr wchar_t KEY[] = L"SYSTEM\\CurrentControlSet\\Control\\Session Manager";
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, KEY, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &key) != ERROR_SUCCESS) return;
    DWORD type = 0, size = 0;
    if (RegQueryValueExW(key, L"PendingFileRenameOperations", nullptr, &type, nullptr, &size) == ERROR_SUCCESS && type == REG_MULTI_SZ && size > 0) {
        std::vector<wchar_t> raw(size / sizeof(wchar_t) + 2, L'\0');
        RegQueryValueExW(key, L"PendingFileRenameOperations", nullptr, nullptr, reinterpret_cast<BYTE*>(raw.data()), &size);
        std::vector<std::wstring> entries;
        for (const wchar_t* at = raw.data(); at < raw.data() + size / sizeof(wchar_t);) {
            const std::wstring entry(at);
            entries.push_back(entry);
            at += entry.size() + 1;
        }
        while (!entries.empty() && entries.back().empty() && entries.size() % 2 == 1) entries.pop_back();
        std::wstring needle = folder.wstring();
        std::transform(needle.begin(), needle.end(), needle.begin(), ::towlower);
        std::vector<std::wstring> kept;
        bool removed = false;
        for (size_t i = 0; i + 1 < entries.size(); i += 2) {
            std::wstring source = entries[i];
            std::transform(source.begin(), source.end(), source.begin(), ::towlower);
            if (entries[i + 1].empty() && source.find(needle) != std::wstring::npos) {
                removed = true;
                continue;
            }
            kept.push_back(entries[i]);
            kept.push_back(entries[i + 1]);
        }
        if (removed) {
            if (kept.empty()) {
                RegDeleteValueW(key, L"PendingFileRenameOperations");
            } else {
                std::wstring joined;
                for (const auto& entry : kept) joined += entry + L'\0';
                joined += L'\0';
                RegSetValueExW(key, L"PendingFileRenameOperations", 0, REG_MULTI_SZ, reinterpret_cast<const BYTE*>(joined.data()),
                               static_cast<DWORD>(joined.size() * sizeof(wchar_t)));
            }
        }
    }
    RegCloseKey(key);
}

void setValue(HKEY key, const wchar_t* name, const std::wstring& value) {
    RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()), static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
}

void setNumber(HKEY key, const wchar_t* name, DWORD value) {
    RegSetValueExW(key, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&value), sizeof value);
}

void addShortcut(const std::filesystem::path& target);

void registerEntries(const std::filesystem::path& opens, const std::filesystem::path& installer) {
    addShortcut(opens);
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, UNINSTALL_KEY, 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr) != ERROR_SUCCESS) return;
    std::error_code error;
    setValue(key, L"DisplayName", L"Hazmap");
    setValue(key, L"Publisher", L"Hazmap");
    setValue(key, L"DisplayIcon", opens.wstring() + L",0");
    setValue(key, L"InstallLocation", opens.parent_path().wstring());
    setValue(key, L"UninstallString", L"\"" + installer.wstring() + L"\" --uninstall");
    setNumber(key, L"NoModify", 1);
    setNumber(key, L"NoRepair", 1);
    const auto size = (samePath(opens, installer) ? 0 : std::filesystem::file_size(opens, error)) + std::filesystem::file_size(installer, error);
    setNumber(key, L"EstimatedSize", static_cast<DWORD>(size / 1024));
    RegCloseKey(key);
}

void removeEntries() {
    DeleteFileW(shortcutPath().c_str());
    RegDeleteKeyW(HKEY_CURRENT_USER, UNINSTALL_KEY);
}

void addShortcut(const std::filesystem::path& target) {
    IShellLinkW* link = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link)))) return;
    link->SetPath(target.c_str());
    link->SetWorkingDirectory(target.parent_path().c_str());
    link->SetDescription(L"Hazmap");
    IPersistFile* file = nullptr;
    if (SUCCEEDED(link->QueryInterface(IID_PPV_ARGS(&file)))) {
        file->Save(shortcutPath().c_str(), TRUE);
        file->Release();
    }
    link->Release();
}

DWORD runElevatedAndWait(HWND owner, const std::wstring& arguments) {
    const auto exe = selfPath();
    SHELLEXECUTEINFOW info{sizeof info};
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_NOZONECHECKS;
    info.hwnd = owner;
    info.lpVerb = L"runas";
    info.lpFile = exe.c_str();
    info.lpParameters = arguments.c_str();
    info.nShow = SW_HIDE;
    if (!ShellExecuteExW(&info) || !info.hProcess) return static_cast<DWORD>(HRESULT_FROM_WIN32(GetLastError()));
    WaitForSingleObject(info.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(info.hProcess, &code);
    CloseHandle(info.hProcess);
    return code;
}

}

namespace setup {

bool alwaysOnTop() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
    DWORD value = 0, size = 0;
    const BOOL ok = GetTokenInformation(token, TokenUIAccess, &value, sizeof value, &size);
    CloseHandle(token);
    return ok && value != 0;
}

std::wstring describe(LPARAM code) {
    wchar_t* message = nullptr;
    const DWORD length = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, static_cast<DWORD>(code), 0,
                                        reinterpret_cast<LPWSTR>(&message), 0, nullptr);
    std::wstring text = length ? std::wstring(message, length) : L"";
    LocalFree(message);
    while (!text.empty() && (text.back() == L'\n' || text.back() == L'\r' || text.back() == L' ' || text.back() == L'.')) text.pop_back();
    wchar_t hex[16];
    swprintf_s(hex, L"0x%08X", static_cast<unsigned>(code));
    return text.empty() ? std::wstring(L"Error ") + hex : text + L" (" + hex + L")";
}

bool launch(const std::filesystem::path& exe, const std::wstring& extra) {
    std::wstring arguments = L"--after " + std::to_wstring(GetCurrentProcessId());
    if (isDev()) arguments += L" --dev";
    if (!extra.empty()) arguments += L" " + extra;
    const std::wstring folder = exe.parent_path().wstring();
    SHELLEXECUTEINFOW info{sizeof info};
    info.fMask = SEE_MASK_NOASYNC | SEE_MASK_NOZONECHECKS;
    info.lpVerb = L"open";
    info.lpFile = exe.c_str();
    info.lpParameters = arguments.c_str();
    info.lpDirectory = folder.c_str();
    info.nShow = SW_SHOWNORMAL;
    const bool ok = ShellExecuteExW(&info) != FALSE;
    logLine(ok ? "started " + narrow(exe.filename().wstring()) : "could not start " + narrow(exe.filename().wstring()) + " (" + std::to_string(GetLastError()) + ")");
    return ok;
}

void wipeUserData() {
    std::error_code error;
    std::filesystem::remove_all(dataFolder(), error);
    std::filesystem::remove_all(logFolder(), error);
    if (!isDev()) RegDeleteKeyValueW(HKEY_CURRENT_USER, RUN_KEY, L"Hazmap");
}

void startWithWindows(bool on) {
    if (!on) {
        RegDeleteKeyValueW(HKEY_CURRENT_USER, RUN_KEY, L"Hazmap");
        return;
    }
    const std::wstring command = L"\"" + selfPath().wstring() + L"\"";
    RegSetKeyValueW(HKEY_CURRENT_USER, RUN_KEY, L"Hazmap", REG_SZ, command.c_str(), static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)));
}

std::filesystem::path installerPath() {
    return plainFolder() / INSTALLER_NAME;
}

std::filesystem::path topExe() {
    return topFolder() / EXE_NAME;
}

std::filesystem::path plainExe() {
    return plainFolder() / EXE_NAME;
}

// hash of the packed hazmap so we can tell if its an update
std::wstring embeddedBuild() {
    HRSRC resource = FindResourceW(nullptr, MAKEINTRESOURCEW(EMBEDDED_HAZMAP), RT_RCDATA);
    if (!resource) return {};
    const auto* raw = static_cast<const std::uint8_t*>(LockResource(LoadResource(nullptr, resource)));
    const DWORD size = SizeofResource(nullptr, resource);
    std::uint64_t hash = 1469598103934665603ull;
    for (DWORD i = 0; i < size; ++i) hash = (hash ^ raw[i]) * 1099511628211ull;
    wchar_t text[17];
    swprintf_s(text, L"%016llx", static_cast<unsigned long long>(hash));
    return text;
}

std::wstring installedBuild() {
    wchar_t value[64] = {};
    DWORD size = sizeof value;
    if (RegGetValueW(HKEY_CURRENT_USER, UNINSTALL_KEY, L"BuildId", RRF_RT_REG_SZ, nullptr, value, &size) != ERROR_SUCCESS) return {};
    return value;
}

bool installedIsCurrent() {
    const std::wstring build = embeddedBuild();
    return !build.empty() && build == installedBuild();
}

std::filesystem::path installedHazmap() {
    if (present(topExe()) && certificateInstalled()) return topExe();
    if (present(plainExe())) return plainExe();
    return {};
}

void closeRunningHazmap() {
    HWND window = nullptr;
    while ((window = FindWindowExW(nullptr, window, HOST_CLASS, nullptr)) != nullptr) {
        DWORD process = 0;
        GetWindowThreadProcessId(window, &process);
        HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE | PROCESS_TERMINATE, FALSE, process);
        if (!handle) handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, process);
        if (!handle) continue;
        wchar_t path[MAX_PATH];
        DWORD size = MAX_PATH;
        if (QueryFullProcessImageNameW(handle, 0, path, &size) && (samePath(path, topExe()) || samePath(path, plainExe()))) {
            PostMessageW(window, WM_CLOSE, 0, 0);
            if (WaitForSingleObject(handle, 5000) == WAIT_TIMEOUT && TerminateProcess(handle, 0)) {
                WaitForSingleObject(handle, 3000);
                logLine("closed a Hazmap that didn't answer");
            }
        }
        CloseHandle(handle);
    }
}

void bringToFront(HWND window) {
    if (!window) return;
    ShowWindow(window, SW_SHOW);
    if (GetForegroundWindow() == window) return;
    const DWORD mine = GetCurrentThreadId();
    const DWORD theirs = GetWindowThreadProcessId(GetForegroundWindow(), nullptr);
    const bool attached = theirs && theirs != mine && AttachThreadInput(mine, theirs, TRUE);
    BringWindowToTop(window);
    SetForegroundWindow(window);
    if (attached) AttachThreadInput(mine, theirs, FALSE);
    if (GetForegroundWindow() == window) return;
    INPUT tap[2]{};
    tap[0].type = INPUT_KEYBOARD;
    tap[0].ki.wVk = VK_MENU;
    tap[1] = tap[0];
    tap[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(2, tap, sizeof(INPUT));
    SetForegroundWindow(window);
}

void startInstall(HWND window, UINT message, HWND owner) {
    const std::wstring arguments = L"--machine-install " + std::to_wstring(reinterpret_cast<UINT_PTR>(window)) + L" " + std::to_wstring(message);
    std::thread([=] {
        const DWORD code = runElevatedAndWait(owner, arguments);
        if (code == 0) PostMessageW(window, message, Installed, 0);
        else if (code == static_cast<DWORD>(HRESULT_FROM_WIN32(ERROR_CANCELLED))) PostMessageW(window, message, InstallDeclined, static_cast<LPARAM>(code));
        else PostMessageW(window, message, InstallFailed, static_cast<LPARAM>(code));
    }).detach();
}

HRESULT installPlain() {
    const auto target = plainExe();
    const auto staging = plainFolder() / (std::wstring(EXE_NAME) + L".new");
    HRESULT result = writeHazmap(staging);
    if (SUCCEEDED(result)) result = placeFile(staging, target);
    if (FAILED(result)) DeleteFileW(staging.c_str());
    return result;
}

void finishInstall(const std::filesystem::path& hazmap) {
    const auto installer = installerPath();
    std::error_code error;
    std::filesystem::create_directories(installer.parent_path(), error);
    if (!samePath(selfPath(), installer)) CopyFileW(selfPath().c_str(), installer.c_str(), FALSE);
    if (samePath(hazmap, topExe())) deleteWithRetry(plainExe());
    registerEntries(hazmap, installer);
    const std::wstring build = embeddedBuild();
    RegSetKeyValueW(HKEY_CURRENT_USER, UNINSTALL_KEY, L"BuildId", REG_SZ, build.c_str(), static_cast<DWORD>((build.size() + 1) * sizeof(wchar_t)));
    logLine("installed " + narrow(hazmap.wstring()));
}

HRESULT resetAll(HWND owner) {
    closeRunningHazmap();
    deleteWithRetry(plainExe());
    if (present(installerPath())) registerEntries(installerPath(), installerPath());
    else removeEntries();
    if (present(topFolder()) || certificateInstalled()) {
        const DWORD code = runElevatedAndWait(owner, L"--machine-reset");
        if (code != 0) {
            logLine("reset: always-on-top not removed (" + narrow(describe(code)) + ")");
            return static_cast<HRESULT>(code);
        }
    }
    logLine("reset: hazmap removed");
    return S_OK;
}

bool alwaysOnTopInstalled() {
    return present(topFolder()) || certificateInstalled();
}

// ask for permission before deleting anything, so saying no leaves hazmap whole
HRESULT removeAlwaysOnTop(HWND owner) {
    if (!alwaysOnTopInstalled()) return S_OK;
    const DWORD code = runElevatedAndWait(owner, L"--machine-reset");
    if (code != 0) logLine("uninstall: always-on-top not removed (" + narrow(describe(code)) + ")");
    return static_cast<HRESULT>(code);
}

int uninstall() {
    closeRunningHazmap();
    logLine("uninstalling");
    wipeUserData();
    deleteWithRetry(plainExe());
    removeEntries();
    const auto installer = installerPath();
    if (samePath(selfPath(), installer)) {
        std::wstring command = L"cmd.exe /c ping -n 3 127.0.0.1 >nul & del /f /q \"" + installer.wstring() + L"\" & rmdir \"" + plainFolder().wstring() + L"\"";
        STARTUPINFOW startup{sizeof startup};
        PROCESS_INFORMATION process{};
        if (CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process)) {
            CloseHandle(process.hThread);
            CloseHandle(process.hProcess);
        }
    } else {
        DeleteFileW(installer.c_str());
        RemoveDirectoryW(plainFolder().c_str());
    }
    return 0;
}

int machineInstall(HWND window, UINT message) {
    const auto folder = topFolder();
    const auto target = folder / EXE_NAME;
    const auto staging = folder / (std::wstring(EXE_NAME) + L".new");
    forgetPendingDeletes(folder);
    HRESULT result = writeHazmap(staging);
    if (FAILED(result)) return static_cast<int>(result);
    const auto fail = [&](HRESULT code) {
        removeCertificates();
        DeleteFileW(staging.c_str());
        return static_cast<int>(code);
    };
    result = setUiAccess(staging, true);
    if (FAILED(result)) return fail(result);

    removeCertificates();
    {
        Key key;
        PCCERT_CONTEXT certificate = nullptr;
        result = key.make();
        if (SUCCEEDED(result)) result = makeCertificate(key, certificate);
        if (SUCCEEDED(result)) result = trust(certificate);
        if (FAILED(result)) {
            if (certificate) CertFreeCertificateContext(certificate);
            return fail(result);
        }
        PostMessageW(window, message, CertificateMade, 0);
        result = sign(staging, certificate, key);
        CertFreeCertificateContext(certificate);
        if (FAILED(result)) return fail(result);
        PostMessageW(window, message, Signed, 0);
        if (!key.drop()) return fail(lastError());
    }
    PostMessageW(window, message, KeyDeleted, 0);
    result = verify(staging);
    if (FAILED(result)) return fail(result);
    closeRunningHazmap();
    result = placeFile(staging, target);
    if (FAILED(result)) return fail(result);
    PostMessageW(window, message, Copied, 0);
    return 0;
}

int machineReset() {
    closeRunningHazmap();
    const HRESULT result = removeCertificates();
    if (FAILED(result)) return static_cast<int>(result);
    forgetPendingDeletes(topFolder());
    if (present(topFolder()) && !removeFolder(topFolder())) return static_cast<int>(lastError());
    return 0;
}

int testSign(const std::filesystem::path& file) {
    std::wofstream report(file.wstring() + L".txt");
    const auto line = [&](const wchar_t* step, HRESULT result) {
        wchar_t hex[16];
        swprintf_s(hex, L"0x%08X", static_cast<unsigned>(result));
        report << step << L": " << hex << L"\n";
        report.flush();
        return SUCCEEDED(result);
    };
    if (!line(L"uiaccess", setUiAccess(file, true))) return 1;
    Key key;
    if (!line(L"key", key.make())) return 1;
    PCCERT_CONTEXT certificate = nullptr;
    if (!line(L"certificate", makeCertificate(key, certificate))) return 1;
    const bool signedOk = line(L"sign", sign(file, certificate, key));
    CertFreeCertificateContext(certificate);
    const std::wstring container = key.container;
    line(L"key deleted", key.drop() ? S_OK : lastError());
    HCRYPTPROV probe = 0;
    report << L"key still there: " << (CryptAcquireContextW(&probe, container.c_str(), PROVIDER, PROV_RSA_AES, CRYPT_SILENT) ? L"yes" : L"no") << L"\n";
    if (probe) CryptReleaseContext(probe, 0);
    line(L"verify", verify(file));
    return signedOk ? 0 : 1;
}

}
