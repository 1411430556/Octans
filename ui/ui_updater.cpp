#include "ui_updater.h"
#include "octans_version.h"
#include <stdio.h>
#include <stdlib.h>

namespace octans_ui {

/* Default dual-source update endpoints (CN fast AtomGit primary + GitHub fallback) */
static constexpr const wchar_t *kUrlAtomGitApi     = L"https://atomgit.com/api/v5/repos/gcw_dkdsv0bD/Octans/releases/latest";
static constexpr const wchar_t *kUrlManifestCn     = L"https://raw.atomgit.com/gcw_dkdsv0bD/Octans/raw/main/latest.json";
static constexpr const wchar_t *kUrlManifestGlobal = L"https://raw.githubusercontent.com/s0ng1v/Octans/main/latest.json";
static constexpr const wchar_t *kUrlGithubApi      = L"https://api.github.com/repos/s0ng1v/Octans/releases/latest";
static constexpr const wchar_t *kDefaultPageCn     = L"https://atomgit.com/gcw_dkdsv0bD/Octans/releases";
static constexpr const wchar_t *kDefaultPageGlobal = L"https://github.com/s0ng1v/Octans/releases/latest";

/* ============================================================================
 * Minimal WinHTTP & CNG BCrypt Dynamic Bindings (ZERO static DLL imports!)
 * ============================================================================ */

typedef LPVOID HINTERNET;
typedef WORD INTERNET_PORT;

static constexpr DWORD kWinHttpAccessDefaultProxy   = 0;
static constexpr DWORD kWinHttpAccessAutomaticProxy = 4;  /* WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY: honors system/Clash proxy */
static constexpr DWORD kWinHttpFlagSecure           = 0x00800000;
static constexpr DWORD kWinHttpQueryStatusCode      = 19;
static constexpr DWORD kWinHttpQueryContentLen      = 5;
static constexpr DWORD kWinHttpQueryFlagNumber      = 0x20000000;

struct WinHttpUrlComponents {
    DWORD dwStructSize;
    LPWSTR lpszScheme;
    DWORD dwSchemeLength;
    int nScheme;
    LPWSTR lpszHostName;
    DWORD dwHostNameLength;
    INTERNET_PORT nPort;
    LPWSTR lpszUserName;
    DWORD dwUserNameLength;
    LPWSTR lpszPassword;
    DWORD dwPasswordLength;
    LPWSTR lpszUrlPath;
    DWORD dwUrlPathLength;
    LPWSTR lpszExtraInfo;
    DWORD dwExtraInfoLength;
};

struct WinHttpApi {
    HMODULE dll = nullptr;
    HINTERNET (WINAPI *Open)(LPCWSTR, DWORD, LPCWSTR, LPCWSTR, DWORD) = nullptr;
    BOOL (WINAPI *SetTimeouts)(HINTERNET, int, int, int, int) = nullptr;
    BOOL (WINAPI *CrackUrl)(LPCWSTR, DWORD, DWORD, WinHttpUrlComponents *) = nullptr;
    HINTERNET (WINAPI *Connect)(HINTERNET, LPCWSTR, INTERNET_PORT, DWORD) = nullptr;
    HINTERNET (WINAPI *OpenRequest)(HINTERNET, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR *, DWORD) = nullptr;
    BOOL (WINAPI *SendRequest)(HINTERNET, LPCWSTR, DWORD, LPVOID, DWORD, DWORD, DWORD_PTR) = nullptr;
    BOOL (WINAPI *ReceiveResponse)(HINTERNET, LPVOID) = nullptr;
    BOOL (WINAPI *QueryHeaders)(HINTERNET, DWORD, LPCWSTR, LPVOID, LPDWORD, LPDWORD) = nullptr;
    BOOL (WINAPI *ReadData)(HINTERNET, LPVOID, DWORD, LPDWORD) = nullptr;
    BOOL (WINAPI *CloseHandle)(HINTERNET) = nullptr;

    bool Load() {
        dll = LoadLibraryW(L"winhttp.dll");
        if (!dll) return false;
        Open            = reinterpret_cast<decltype(Open)>(GetProcAddress(dll, "WinHttpOpen"));
        SetTimeouts     = reinterpret_cast<decltype(SetTimeouts)>(GetProcAddress(dll, "WinHttpSetTimeouts"));
        CrackUrl        = reinterpret_cast<decltype(CrackUrl)>(GetProcAddress(dll, "WinHttpCrackUrl"));
        Connect         = reinterpret_cast<decltype(Connect)>(GetProcAddress(dll, "WinHttpConnect"));
        OpenRequest     = reinterpret_cast<decltype(OpenRequest)>(GetProcAddress(dll, "WinHttpOpenRequest"));
        SendRequest     = reinterpret_cast<decltype(SendRequest)>(GetProcAddress(dll, "WinHttpSendRequest"));
        ReceiveResponse = reinterpret_cast<decltype(ReceiveResponse)>(GetProcAddress(dll, "WinHttpReceiveResponse"));
        QueryHeaders    = reinterpret_cast<decltype(QueryHeaders)>(GetProcAddress(dll, "WinHttpQueryHeaders"));
        ReadData        = reinterpret_cast<decltype(ReadData)>(GetProcAddress(dll, "WinHttpReadData"));
        CloseHandle     = reinterpret_cast<decltype(CloseHandle)>(GetProcAddress(dll, "WinHttpCloseHandle"));
        return Open && SetTimeouts && CrackUrl && Connect && OpenRequest &&
               SendRequest && ReceiveResponse && QueryHeaders && ReadData && CloseHandle;
    }

    ~WinHttpApi() {
        if (dll) FreeLibrary(dll);
    }
};

/* Dynamic CNG BCrypt SHA-256 (bcrypt.dll, built into Windows 7/10/11) */
typedef LONG NTSTATUS_T;
typedef PVOID BCRYPT_ALG_HANDLE_T;
typedef PVOID BCRYPT_HASH_HANDLE_T;

static bool ComputeFileSha256Hex(const wchar_t *path, char out_hex[65]) {
    if (!path || !out_hex) return false;
    out_hex[0] = '\0';

    HMODULE bcdll = LoadLibraryW(L"bcrypt.dll");
    if (!bcdll) return false;

    auto pOpenAlg  = reinterpret_cast<NTSTATUS_T(WINAPI *)(BCRYPT_ALG_HANDLE_T *, LPCWSTR, LPCWSTR, ULONG)>(GetProcAddress(bcdll, "BCryptOpenAlgorithmProvider"));
    auto pCloseAlg = reinterpret_cast<NTSTATUS_T(WINAPI *)(BCRYPT_ALG_HANDLE_T, ULONG)>(GetProcAddress(bcdll, "BCryptCloseAlgorithmProvider"));
    auto pGetProp  = reinterpret_cast<NTSTATUS_T(WINAPI *)(PVOID, LPCWSTR, PUCHAR, ULONG, ULONG *, ULONG)>(GetProcAddress(bcdll, "BCryptGetProperty"));
    auto pCreateH  = reinterpret_cast<NTSTATUS_T(WINAPI *)(BCRYPT_ALG_HANDLE_T, BCRYPT_HASH_HANDLE_T *, PUCHAR, ULONG, PUCHAR, ULONG, ULONG)>(GetProcAddress(bcdll, "BCryptCreateHash"));
    auto pHashData = reinterpret_cast<NTSTATUS_T(WINAPI *)(BCRYPT_HASH_HANDLE_T, PUCHAR, ULONG, ULONG)>(GetProcAddress(bcdll, "BCryptHashData"));
    auto pFinishH  = reinterpret_cast<NTSTATUS_T(WINAPI *)(BCRYPT_HASH_HANDLE_T, PUCHAR, ULONG, ULONG)>(GetProcAddress(bcdll, "BCryptFinishHash"));
    auto pDestroyH = reinterpret_cast<NTSTATUS_T(WINAPI *)(BCRYPT_HASH_HANDLE_T)>(GetProcAddress(bcdll, "BCryptDestroyHash"));

    if (!pOpenAlg || !pCloseAlg || !pGetProp || !pCreateH || !pHashData || !pFinishH || !pDestroyH) {
        FreeLibrary(bcdll);
        return false;
    }

    HANDLE fh = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (fh == INVALID_HANDLE_VALUE) {
        FreeLibrary(bcdll);
        return false;
    }

    bool ok = false;
    BCRYPT_ALG_HANDLE_T alg = nullptr;
    BCRYPT_HASH_HANDLE_T hash = nullptr;
    BYTE *obj_buf = nullptr;

    if (pOpenAlg(&alg, L"SHA256", nullptr, 0) >= 0) {
        DWORD obj_len = 0, cb_res = 0;
        if (pGetProp(alg, L"ObjectLength", reinterpret_cast<PUCHAR>(&obj_len), sizeof(obj_len), &cb_res, 0) >= 0 && obj_len > 0) {
            obj_buf = static_cast<BYTE *>(malloc(obj_len));
            if (obj_buf && pCreateH(alg, &hash, obj_buf, obj_len, nullptr, 0, 0) >= 0) {
                BYTE io[16384];
                DWORD rd = 0;
                bool read_ok = true;
                while (read_ok) {
                    if (!ReadFile(fh, io, sizeof(io), &rd, nullptr)) { read_ok = false; break; }
                    if (rd == 0) break;
                    if (pHashData(hash, io, rd, 0) < 0) {
                        read_ok = false;
                        break;
                    }
                }
                BYTE digest[32] = {};
                if (read_ok && pFinishH(hash, digest, sizeof(digest), 0) >= 0) {
                    static const char kHex[] = "0123456789abcdef";
                    for (int i = 0; i < 32; ++i) {
                        out_hex[i * 2]     = kHex[(digest[i] >> 4) & 0x0F];
                        out_hex[i * 2 + 1] = kHex[digest[i] & 0x0F];
                    }
                    out_hex[64] = '\0';
                    ok = true;
                }
            }
        }
    }

    if (hash) pDestroyH(hash);
    if (obj_buf) free(obj_buf);
    if (alg) pCloseAlg(alg, 0);
    CloseHandle(fh);
    FreeLibrary(bcdll);
    return ok;
}

/* ============================================================================
 * Semver & Lightweight JSON Parsing Helpers
 * ============================================================================ */

static void ParseSemverTriple(const char *s, int out[3]) {
    out[0] = out[1] = out[2] = 0;
    if (!s) return;
    while (*s == ' ' || *s == '\t' || *s == 'v' || *s == 'V') ++s;
    for (int i = 0; i < 3 && *s; ++i) {
        int val = 0;
        while (*s >= '0' && *s <= '9') {
            val = val * 10 + (*s - '0');
            ++s;
        }
        out[i] = val;
        if (*s == '.') ++s;
        else break;
    }
}

int CompareSemver(const char *a, const char *b) {
    int va[3], vb[3];
    ParseSemverTriple(a, va);
    ParseSemverTriple(b, vb);
    for (int i = 0; i < 3; ++i) {
        if (va[i] != vb[i]) return (va[i] > vb[i]) ? 1 : -1;
    }
    return 0;
}

static bool JsonExtractString(const char *json, const char *key, char *out, size_t cap) {
    if (!json || !key || !out || cap < 2) return false;
    out[0] = '\0';

    char pat[64];
    _snprintf(pat, sizeof(pat) - 1, "\"%s\"", key);
    pat[sizeof(pat) - 1] = '\0';

    const char *p = strstr(json, pat);
    if (!p) return false;
    p += strlen(pat);
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
    if (*p != ':') return false;
    ++p;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
    if (*p != '\"') return false;
    ++p;

    size_t pos = 0;
    while (*p && *p != '\"' && pos + 1 < cap) {
        if (*p == '\\' && p[1]) {
            ++p;
            if (*p == 'n') out[pos++] = '\n';
            else if (*p == 'r') { /* skip */ }
            else if (*p == 't') out[pos++] = ' ';
            else out[pos++] = *p;
            ++p;
        } else {
            out[pos++] = *p++;
        }
    }
    out[pos] = '\0';
    return pos > 0 && *p == '"';
}

static void Utf8ToWide(const char *u8, wchar_t *out, size_t cap) {
    if (!out || cap == 0) return;
    out[0] = L'\0';
    if (!u8 || !u8[0]) return;
    MultiByteToWideChar(CP_UTF8, 0, u8, -1, out, static_cast<int>(cap));
    out[cap - 1] = L'\0';
}

/* Strip inline Markdown (**bold**, __em__, `code`, [text](url)) into clean plain UTF-8. */
static size_t CleanMarkdownInline(const char *src, size_t len, char *dst, size_t cap) {
    size_t j = 0;
    for (size_t i = 0; i < len && j + 1 < cap; ) {
        if ((src[i] == '*' && i + 1 < len && src[i + 1] == '*') ||
            (src[i] == '_' && i + 1 < len && src[i + 1] == '_')) {
            i += 2;
            continue;
        }
        if (src[i] == '`') {
            ++i;
            continue;
        }
        if (src[i] == '[') {
            const char *close_b = static_cast<const char *>(memchr(src + i + 1, ']', len - i - 1));
            if (close_b && (close_b + 1) < (src + len) && close_b[1] == '(') {
                const char *close_p = static_cast<const char *>(memchr(close_b + 2, ')', static_cast<size_t>((src + len) - (close_b + 2))));
                if (close_p) {
                    size_t l_len = static_cast<size_t>(close_b - (src + i + 1));
                    for (size_t k = 0; k < l_len && j + 1 < cap; ++k) {
                        dst[j++] = src[i + 1 + k];
                    }
                    i = static_cast<size_t>((close_p + 1) - src);
                    continue;
                }
            }
        }
        dst[j++] = src[i++];
    }
    dst[j] = '\0';
    return j;
}

static bool ContainsAnyStr(const char *s, size_t len, const char *const *pats, size_t n_pats) {
    for (size_t p = 0; p < n_pats; ++p) {
        size_t plen = strlen(pats[p]);
        if (plen == 0 || plen > len) continue;
        for (size_t i = 0; i + plen <= len; ++i) {
            if (memcmp(s + i, pats[p], plen) == 0) return true;
        }
    }
    return false;
}

/* Extract human-readable changelog lines from Release Markdown or latest.json notes. */
static void FormatReleaseNotesFromMarkdown(const char *raw, char *out, size_t cap) {
    if (!out || cap < 2) return;
    out[0] = '\0';
    if (!raw || !raw[0]) return;

    size_t out_pos = 0;
    char fallback_title[192] = {};
    char cleaned[512];
    static const char *const kStopHeadings[] = { "\xE8\xB4\xA8\xE9\x87\x8F", "\xE6\xA0\xA1\xE9\xAA\x8C", "SHA", "Quality" };

    const char *p = raw;
    while (*p && out_pos + 8 < cap) {
        const char *nl = strchr(p, '\n');
        size_t raw_len = nl ? static_cast<size_t>(nl - p) : strlen(p);
        while (raw_len > 0 && p[raw_len - 1] == '\r') --raw_len;

        size_t lead = 0;
        while (lead < raw_len && (p[lead] == ' ' || p[lead] == '\t')) ++lead;
        const char *ls = p + lead;
        size_t llen = raw_len - lead;
        while (llen > 0 && (ls[llen - 1] == ' ' || ls[llen - 1] == '\t')) --llen;

        p = nl ? (nl + 1) : (p + raw_len);
        if (llen == 0 || ls[0] == '|') continue;
        if (llen >= 3 && ((ls[0] == '-' && ls[1] == '-' && ls[2] == '-') ||
                          (ls[0] == '*' && ls[1] == '*' && ls[2] == '*') ||
                          (ls[0] == '_' && ls[1] == '_' && ls[2] == '_'))) {
            continue;
        }

        if (ls[0] == '#') {
            if (ContainsAnyStr(ls, llen, kStopHeadings, 4)) break;
            if (!fallback_title[0]) {
                const char *sep = nullptr;
                for (size_t k = 0; k + 3 <= llen; ++k) {
                    if (memcmp(ls + k, "\xE2\x80\x94", 3) == 0) { sep = ls + k + 3; break; }
                    if (memcmp(ls + k, " - ", 3) == 0) { sep = ls + k + 3; break; }
                }
                if (sep) {
                    size_t slen = static_cast<size_t>((ls + llen) - sep);
                    while (slen > 0 && (*sep == ' ' || *sep == '\t')) { ++sep; --slen; }
                    if (slen > 0) CleanMarkdownInline(sep, slen, fallback_title, sizeof(fallback_title));
                }
            }
            continue;
        }

        const char *prefix = "";
        if (llen >= 2 && (ls[0] == '-' || ls[0] == '*') && ls[1] == ' ') {
            ls += 2;
            llen -= 2;
            while (llen > 0 && *ls == ' ') { ++ls; --llen; }
            prefix = (lead >= 2) ? "  \xC2\xB7 " : "\xE2\x80\xA2 ";
        }
        if (llen == 0) continue;

        size_t clen = CleanMarkdownInline(ls, llen, cleaned, sizeof(cleaned));
        if (clen == 0) continue;

        size_t plen = strlen(prefix);
        size_t nl_need = (out_pos > 0) ? 1u : 0u;
        size_t avail = (out_pos + nl_need + plen < cap) ? (cap - 1 - out_pos - nl_need - plen) : 0u;
        if (avail < 4u) break;

        if (nl_need) out[out_pos++] = '\n';
        if (plen > 0) {
            memcpy(out + out_pos, prefix, plen);
            out_pos += plen;
        }
        size_t cpy = (clen < avail) ? clen : avail;
        if (cpy < clen) {
            while (cpy > 0 && (static_cast<unsigned char>(cleaned[cpy]) & 0xC0u) == 0x80u) {
                --cpy;
            }
        }
        memcpy(out + out_pos, cleaned, cpy);
        out_pos += cpy;
        out[out_pos] = '\0';
    }

    if (out_pos == 0 && fallback_title[0]) {
        strncpy(out, fallback_title, cap - 1);
        out[cap - 1] = '\0';
    }
}

uint64_t GetCurrentUnixTimeSec() {
    FILETIME ft = {};
    GetSystemTimeAsFileTime(&ft);
    ULARGE_INTEGER uli = {};
    uli.LowPart  = ft.dwLowDateTime;
    uli.HighPart = ft.dwHighDateTime;
    /* FILETIME is 100ns intervals since 1601-01-01; Unix epoch offset is 11644473600s. */
    uint64_t sec1601 = uli.QuadPart / 10000000ULL;
    return (sec1601 > 11644473600ULL) ? (sec1601 - 11644473600ULL) : 0ULL;
}

/* ============================================================================
 * WinHTTP GET (Text or Streaming File Download)
 * ============================================================================ */

static HINTERNET OpenWinHttpSession(WinHttpApi &api) {
    HINTERNET hSes = api.Open(L"Octans/" OCTANS_VERSION_WSTR, kWinHttpAccessAutomaticProxy, nullptr, nullptr, 0);
    if (!hSes) {
        hSes = api.Open(L"Octans/" OCTANS_VERSION_WSTR, kWinHttpAccessDefaultProxy, nullptr, nullptr, 0);
    }
    return hSes;
}

static bool HttpGetToBuffer(WinHttpApi &api, const wchar_t *url, char *out_buf, size_t max_bytes, size_t *out_len) {
    if (!url || !url[0] || !out_buf || max_bytes < 2) return false;
    out_buf[0] = '\0';
    if (out_len) *out_len = 0;

    wchar_t host[256] = {};
    wchar_t path[1024] = {};
    WinHttpUrlComponents uc = {};
    uc.dwStructSize = sizeof(uc);
    uc.lpszHostName = host;
    uc.dwHostNameLength = 255;
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = 1023;
    if (!api.CrackUrl(url, 0, 0, &uc)) return false;

    bool is_https = (uc.nScheme == 2);
    HINTERNET hSes = OpenWinHttpSession(api);
    if (!hSes) return false;
    api.SetTimeouts(hSes, 3500, 3500, 4000, 5000);

    bool ok = false;
    HINTERNET hCon = api.Connect(hSes, host, uc.nPort, 0);
    if (hCon) {
        HINTERNET hReq = api.OpenRequest(hCon, L"GET", path[0] ? path : L"/", nullptr, nullptr, nullptr, is_https ? kWinHttpFlagSecure : 0);
        if (hReq) {
            const wchar_t *hdrs = L"Accept: application/json\r\nCache-Control: no-cache\r\n";
            if (api.SendRequest(hReq, hdrs, static_cast<DWORD>(wcslen(hdrs)), nullptr, 0, 0, 0) &&
                api.ReceiveResponse(hReq, nullptr)) {
                DWORD status = 0, slen = sizeof(status);
                api.QueryHeaders(hReq, kWinHttpQueryStatusCode | kWinHttpQueryFlagNumber, nullptr, &status, &slen, nullptr);
                if (status >= 200 && status < 300) {
                    size_t total = 0;
                    DWORD avail = 0;
                    while (total + 1 < max_bytes) {
                        DWORD want = static_cast<DWORD>((max_bytes - 1 - total > 4096) ? 4096 : (max_bytes - 1 - total));
                        if (!api.ReadData(hReq, out_buf + total, want, &avail)) { total = 0; break; }
                        if (!avail) break;
                        total += avail;
                    }
                    out_buf[total] = '\0';
                    if (out_len) *out_len = total;
                    ok = (total > 2 && total + 1 < max_bytes);
                }
            }
            api.CloseHandle(hReq);
        }
        api.CloseHandle(hCon);
    }
    api.CloseHandle(hSes);
    return ok;
}

bool UpdaterHttpGetToBuffer(const wchar_t *url, char *out_buf, size_t max_bytes, size_t *out_len) {
    WinHttpApi api;
    if (!api.Load()) return false;
    return HttpGetToBuffer(api, url, out_buf, max_bytes, out_len);
}

int HttpPostJsonSync(const wchar_t *url, const char *body, size_t body_len,
                     char *resp, size_t resp_cap, size_t *resp_len) {
    if (resp && resp_cap) resp[0] = '\0';
    if (resp_len) *resp_len = 0;
    if (!url || !url[0] || !body || body_len == 0) return -1;

    WinHttpApi api;
    if (!api.Load()) return -1;

    wchar_t host[256] = {};
    wchar_t path[1024] = {};
    WinHttpUrlComponents uc = {};
    uc.dwStructSize = sizeof(uc);
    uc.lpszHostName = host;
    uc.dwHostNameLength = 255;
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = 1023;
    if (!api.CrackUrl(url, 0, 0, &uc)) return -1;

    bool is_https = (uc.nScheme == 2);
    HINTERNET hSes = api.Open(L"Octans/" OCTANS_VERSION_WSTR, kWinHttpAccessAutomaticProxy, nullptr, nullptr, 0);
    if (!hSes) hSes = api.Open(L"Octans/" OCTANS_VERSION_WSTR, kWinHttpAccessDefaultProxy, nullptr, nullptr, 0);
    if (!hSes) return -1;

    api.SetTimeouts(hSes, 4000, 4000, 6000, 8000);
    int status = 0;
    HINTERNET hCon = api.Connect(hSes, host, uc.nPort, 0);
    if (hCon) {
        HINTERNET hReq = api.OpenRequest(hCon, L"POST", path[0] ? path : L"/",
                                         nullptr, nullptr, nullptr,
                                         is_https ? kWinHttpFlagSecure : 0);
        if (hReq) {
            const wchar_t *hdrs = L"Content-Type: application/json; charset=utf-8\r\n";
            BOOL sent = api.SendRequest(hReq, hdrs, static_cast<DWORD>(wcslen(hdrs)),
                                        const_cast<char *>(body), static_cast<DWORD>(body_len),
                                        static_cast<DWORD>(body_len), 0);
            if (sent && api.ReceiveResponse(hReq, nullptr)) {
                DWORD code = 0, clen = sizeof(code);
                api.QueryHeaders(hReq, kWinHttpQueryStatusCode | kWinHttpQueryFlagNumber,
                                 nullptr, &code, &clen, nullptr);
                status = static_cast<int>(code);
                if (resp && resp_cap > 1) {
                    size_t total = 0;
                    DWORD avail = 0;
                    while (total + 1u < resp_cap) {
                        DWORD want = static_cast<DWORD>((resp_cap - 1u - total > 2048u) ? 2048u : (resp_cap - 1u - total));
                        if (!api.ReadData(hReq, resp + total, want, &avail) || avail == 0) break;
                        total += avail;
                    }
                    resp[total] = '\0';
                    if (resp_len) *resp_len = total;
                }
            }
            api.CloseHandle(hReq);
        }
        api.CloseHandle(hCon);
    }
    api.CloseHandle(hSes);
    return status;
}

static bool HttpDownloadToFile(
    WinHttpApi &api,
    const wchar_t *url,
    const wchar_t *dest_path,
    UpdateProgressFn cb,
    void *user_ctx,
    volatile LONG *cancel
) {
    if (!url || !url[0] || !dest_path || !dest_path[0]) return false;

    wchar_t host[256] = {};
    wchar_t path[1024] = {};
    WinHttpUrlComponents uc = {};
    uc.dwStructSize = sizeof(uc);
    uc.lpszHostName = host;
    uc.dwHostNameLength = 255;
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = 1023;
    if (!api.CrackUrl(url, 0, 0, &uc)) return false;

    bool is_https = (uc.nScheme == 2);
    HINTERNET hSes = OpenWinHttpSession(api);
    if (!hSes) return false;
    api.SetTimeouts(hSes, 5000, 6000, 15000, 30000);

    bool ok = false;
    HINTERNET hCon = api.Connect(hSes, host, uc.nPort, 0);
    if (hCon) {
        HINTERNET hReq = api.OpenRequest(hCon, L"GET", path[0] ? path : L"/", nullptr, nullptr, nullptr, is_https ? kWinHttpFlagSecure : 0);
        if (hReq) {
            if (api.SendRequest(hReq, nullptr, 0, nullptr, 0, 0, 0) &&
                api.ReceiveResponse(hReq, nullptr)) {
                DWORD status = 0, slen = sizeof(status);
                api.QueryHeaders(hReq, kWinHttpQueryStatusCode | kWinHttpQueryFlagNumber, nullptr, &status, &slen, nullptr);
                DWORD content_len = 0, clen_sz = sizeof(content_len);
                api.QueryHeaders(hReq, kWinHttpQueryContentLen | kWinHttpQueryFlagNumber, nullptr, &content_len, &clen_sz, nullptr);

                if (status >= 200 && status < 300) {
                    HANDLE fh = CreateFileW(dest_path, GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
                    if (fh != INVALID_HANDLE_VALUE) {
                        BYTE buf[16384];
                        DWORD got = 0;
                        uint64_t total = 0;
                        BYTE first2[2] = { 0, 0 };
                        bool write_ok = true;
                        int last_pct = -1;

                        while (write_ok) {
                            if ((cancel && InterlockedCompareExchange(cancel, 0, 0)) ||
                                !api.ReadData(hReq, buf, sizeof(buf), &got)) { write_ok = false; break; }
                            if (!got) break;
                            for (DWORD i = 0; total + i < 2 && i < got; ++i)
                                first2[total + i] = buf[i];
                            DWORD wr = 0;
                            if (!WriteFile(fh, buf, got, &wr, nullptr) || wr != got) {
                                write_ok = false;
                                break;
                            }
                            total += got;
                            if (cb) {
                                int pct = (content_len > 0)
                                    ? static_cast<int>((total * 95ULL) / content_len)
                                    : static_cast<int>((total / 32768ULL) % 90ULL);
                                if (pct > 95) pct = 95;
                                if (pct != last_pct) {
                                    last_pct = pct;
                                    cb(pct, false, user_ctx);
                                }
                            }
                        }
                        CloseHandle(fh);
                        /* Sanity: Windows PE installer must start with "MZ" and be >= 100 KB */
                        if (write_ok && (!content_len || content_len == total) && total >= 102400ULL && first2[0] == 'M' && first2[1] == 'Z') {
                            ok = true;
                        } else {
                            DeleteFileW(dest_path);
                        }
                    }
                }
            }
            api.CloseHandle(hReq);
        }
        api.CloseHandle(hCon);
    }
    api.CloseHandle(hSes);
    return ok;
}

/* ============================================================================
 * Public Update API
 * ============================================================================ */

static bool ValidVersion(const char *s) {
    for (int part = 0; part < 3; ++part) {
        const char *begin = s;
        while (*s >= '0' && *s <= '9') ++s;
        if (s == begin || s - begin > 5 || (s - begin > 1 && *begin == '0')) return false;
        if (part < 2 && *s++ != '.') return false;
    }
    return !*s;
}

static bool ValidDigest(const char *s) {
    return strlen(s) == 64 && strspn(s, "0123456789abcdefABCDEF") == 64;
}

static bool JsonTrue(const char *body, const char *field) {
    const char *p = strstr(body, field);
    if (!p) return false;
    p += strlen(field);
    p += strspn(p, " \t\r\n");
    if (*p++ != ':') return false;
    return !strncmp(p + strspn(p, " \t\r\n"), "true", 4);
}

/* GitHub places digest before the URL and nests uploader inside the asset.
 * Limit both fields to one asset, regardless of order. */
static bool InstallerDigest(char *body, const char *expected, char sha[65]) {
    char *p = strstr(body, "\"assets\"");
    if (!p || !(p = strchr(p, '['))) return false;
    int depth = 0;
    char *start = nullptr;
    for (++p; *p; ++p) {
        if (*p == '"') {
            while (*++p && *p != '"') if (*p == '\\' && p[1]) ++p;
            if (!*p) break;
        } else if (!depth && *p == ']') break;
        else if (*p == '{') {
            if (!depth++) start = p;
        } else if (*p == '}' && depth && !--depth) {
            char url[300], digest[80];
            *p = 0;
            bool found = JsonExtractString(start, "browser_download_url", url, sizeof(url)) &&
                         !strcmp(url, expected) && JsonExtractString(start, "digest", digest, sizeof(digest)) &&
                         !_strnicmp(digest, "sha256:", 7) && ValidDigest(digest + 7);
            *p = '}';
            if (found) { memcpy(sha, digest + 7, 65); return true; }
        }
    }
    return false;
}

static bool ParseRelease(char *body, bool cn, bool manifest, UpdateInfo *out) {
    char tag[40] = {};
    if (!JsonExtractString(body, manifest ? "version" : "tag_name", tag, sizeof(tag)) ||
        JsonTrue(body, "\"draft\"") || JsonTrue(body, "\"prerelease\"")) return false;
    const char *ver = tag + (*tag == 'v' || *tag == 'V');
    if (!ValidVersion(ver)) return false;
    strcpy(out->latest_version, ver);
    char urls[2][256] = {};
    static const char *const bases[] = {"https://atomgit.com/gcw_dkdsv0bD/Octans", "https://github.com/s0ng1v/Octans"};
    for (int i = 0; i < 2; ++i)
        snprintf(urls[i], sizeof(urls[i]), "%s/releases/download/v%s/Octans-Setup-v%s.exe", bases[i], ver, ver);
    if (manifest) {
        char url[300], sha[80];
        if (!JsonExtractString(body, "sha256", sha, sizeof(sha)) || !ValidDigest(sha) ||
            !JsonExtractString(body, cn ? "download_cn" : "download_global", url, sizeof(url)) ||
            strcmp(url, urls[cn ? 0 : 1])) return false;
        memcpy(out->sha256, sha, 65);
    } else if (!InstallerDigest(body, urls[cn ? 0 : 1], out->sha256)) return false;
    Utf8ToWide(urls[0], out->download_cn, 256);
    Utf8ToWide(urls[1], out->download_global, 256);
    wcscpy(out->page_cn, kDefaultPageCn);
    wcscpy(out->page_global, kDefaultPageGlobal);
    char raw[4096] = {}, fmt[1024] = {};
    JsonExtractString(body, manifest ? "notes" : "body", raw, sizeof(raw));
    FormatReleaseNotesFromMarkdown(raw, fmt, sizeof(fmt));
    Utf8ToWide(fmt, out->release_notes, 1024);
    out->used_cn_mirror = cn;
    out->has_update = CompareSemver(ver, OCTANS_VERSION_STR) > 0;
    return true;
}

static bool ResolveUpdates(WinHttpApi &api, UpdateInfo *out, bool manual, volatile LONG *cancel,
                           decltype(&HttpGetToBuffer) fetch) {
    constexpr size_t cap = 65536;
    auto body = static_cast<char *>(malloc(cap));
    if (!body) return false;
    const wchar_t *sources[] = {kUrlAtomGitApi, kUrlGithubApi, kUrlManifestCn, kUrlManifestGlobal};
    bool available[2] = {};
    char highest[32] = {};
    bool conflict = false;
    for (int i = 0; i < 4; ++i) {
        // Background checks stop on the first valid response. A click compares both platforms.
        int platform = i % 2;
        if (cancel && InterlockedCompareExchange(cancel, 0, 0)) break;
        if (available[platform] || !fetch(api, sources[i], body, cap, nullptr)) continue;
        UpdateInfo next = {};
        bool valid = ParseRelease(body, !platform, i >= 2, &next);
        if (CompareSemver(next.latest_version, highest) > 0) strcpy(highest, next.latest_version);
        if (!valid) continue;
        available[platform] = true;
        int cmp = CompareSemver(next.latest_version, out->latest_version);
        if (!out->latest_version[0] || cmp > 0) *out = next;
        else if (!cmp && _stricmp(next.sha256, out->sha256)) conflict = true;
        if (!manual) break;
    }
    free(body);
    if (conflict || CompareSemver(highest, out->latest_version) > 0 ||
        (manual && *out->latest_version && CompareSemver(out->latest_version, OCTANS_VERSION_STR) < 0)) {
        *out = {};
        wcscpy(out->error_msg, L"更新源尚未同步或校验码不一致，请稍后重试。");
    }
    return out->latest_version[0] != 0;
}

bool CheckForUpdatesSync(UpdateInfo *out, bool manual, volatile LONG *cancel) {
    if (!out) return false;
    *out = {};
    WinHttpApi api;
    if (api.Load() && ResolveUpdates(api, out, manual, cancel, HttpGetToBuffer)) return true;
    if (!*out->error_msg) wcscpy(out->error_msg, L"无法确认最新版本，请检查网络后重试。");
    return false;
}

bool ConfirmUpdate(const UpdateInfo &previous, UpdateInfo *fresh) {
    int cmp = CompareSemver(fresh->latest_version, previous.latest_version);
    if (fresh->has_update && cmp >= 0 && ValidDigest(fresh->sha256) &&
        (cmp || !previous.sha256[0] || !_stricmp(previous.sha256, fresh->sha256))) return true;
    wcscpy(fresh->error_msg, L"更新源与上次检查的版本或校验码不一致，请稍后重试。");
    return false;
}

bool DownloadAndVerifyInstallerSync(
    const UpdateInfo &info,
    UpdateProgressFn cb,
    void *user_ctx,
    wchar_t *out_exe_path,
    size_t out_cap,
    wchar_t *err_msg,
    size_t err_cap,
    volatile LONG *cancel
) {
    if (!out_exe_path || out_cap < 32) return false;
    out_exe_path[0] = L'\0';
    if (err_msg && err_cap > 0) err_msg[0] = L'\0';

    WinHttpApi api;
    if (!api.Load()) {
        if (err_msg && err_cap) wcsncpy(err_msg, L"\u7cfb\u7edf\u7f51\u7edc\u7ec4\u4ef6\u4e0d\u53ef\u7528", err_cap - 1);
        return false;
    }

    wchar_t tmp_dir[MAX_PATH] = {};
    DWORD n = GetTempPathW(MAX_PATH, tmp_dir);
    if (!n || n >= MAX_PATH || !ValidVersion(info.latest_version) || !ValidDigest(info.sha256)) {
        if (err_msg && err_cap) wcsncpy_s(err_msg, err_cap, L"更新信息不完整或临时目录不可用。", _TRUNCATE);
        return false;
    }
    wchar_t ver[32] = {};
    Utf8ToWide(info.latest_version, ver, ARRAYSIZE(ver));
    // A cancelled download can still be winding down when the user starts a new one.
    static volatile LONG sequence = 0;
    if (_snwprintf_s(out_exe_path, out_cap, _TRUNCATE, L"%lsOctans-Setup-v%ls-%lu-%ld.exe",
                     tmp_dir, ver, GetCurrentProcessId(), InterlockedIncrement(&sequence)) < 0) return false;
    bool mismatch = false;
    const wchar_t *urls[] = {info.download_cn, info.download_global};
    for (int i = 0; i < 2; ++i) {
        if (cancel && InterlockedCompareExchange(cancel, 0, 0)) break;
        int mirror = info.used_cn_mirror ? i : 1-i;
        if (cb) cb(0, false, user_ctx);
        if (!HttpDownloadToFile(api, urls[mirror], out_exe_path, cb, user_ctx, cancel)) continue;
        if (cb) cb(97, true, user_ctx);
        char actual[65] = {};
        if (ComputeFileSha256Hex(out_exe_path, actual) && !_stricmp(actual, info.sha256)) return true;
        DeleteFileW(out_exe_path);
        mismatch = true;
    }
    out_exe_path[0] = 0;
    if (err_msg && err_cap) wcsncpy_s(err_msg, err_cap, mismatch
        ? L"安装包 SHA-256 校验失败，已停止更新。" : L"下载未完成，请稍后重试或手动下载。", _TRUNCATE);
    return false;
}

bool LaunchSilentInstaller(const wchar_t *exe_path) {
    if (!exe_path || !exe_path[0]) return false;
    HINSTANCE res = ShellExecuteW(
        nullptr,
        L"open",
        exe_path,
        L"/SILENT /NORESTART /CLOSEAPPLICATIONS",
        nullptr,
        SW_SHOWNORMAL
    );
    return reinterpret_cast<intptr_t>(res) > 32;
}

} /* namespace octans_ui */
