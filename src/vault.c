#include "browser.h"
#include <bcrypt.h>
#include <stdio.h>
#include <string.h>

#define VAULT_MAGIC         0x31565834U /* "4XV1" */
#define VAULT_VERSION       1U
#define VAULT_PBKDF2_ITERS  200000U
#define VAULT_SALT_LEN      16U
#define VAULT_NONCE_LEN     12U
#define VAULT_TAG_LEN       16U
#define VAULT_KEY_LEN       32U

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint32_t version;
    uint32_t iters;
    uint32_t count;
    uint8_t  salt[VAULT_SALT_LEN];
    uint8_t  nonce[VAULT_NONCE_LEN];
} VaultHeader;

static int        g_unlocked = 0;
static uint8_t    g_key[VAULT_KEY_LEN];
static uint8_t    g_salt[VAULT_SALT_LEN];
static VaultEntry g_entries[VAULT_MAX_ENTRIES];
static int        g_count = 0;

static int derive_key_pbkdf2(const char *pw, const uint8_t *salt, uint32_t iters, uint8_t *out_key) {
    if (!pw || !salt || !out_key) return 0;
    BCRYPT_ALG_HANDLE hPrf = NULL;
    NTSTATUS st = BCryptOpenAlgorithmProvider(&hPrf, BCRYPT_SHA256_ALGORITHM, NULL, BCRYPT_ALG_HANDLE_HMAC_FLAG);
    if (st < 0 || !hPrf) return 0;

    st = BCryptDeriveKeyPBKDF2(
        hPrf,
        (PUCHAR)pw, (ULONG)strlen(pw),
        (PUCHAR)salt, VAULT_SALT_LEN,
        (ULONGLONG)iters,
        out_key, VAULT_KEY_LEN,
        0
    );
    BCryptCloseAlgorithmProvider(hPrf, 0);
    return st >= 0;
}

static int aes_gcm_crypt(
    int encrypt,
    const uint8_t *key,
    const uint8_t *nonce,
    const uint8_t *aad, ULONG aad_len,
    const uint8_t *in_buf, ULONG in_len,
    uint8_t *out_buf,
    uint8_t *tag)
{
    BCRYPT_ALG_HANDLE hAes = NULL;
    BCRYPT_KEY_HANDLE hKey = NULL;
    int ok = 0;

    if (BCryptOpenAlgorithmProvider(&hAes, BCRYPT_AES_ALGORITHM, NULL, 0) < 0 || !hAes) {
        return 0;
    }
    if (BCryptSetProperty(hAes, BCRYPT_CHAINING_MODE,
            (PUCHAR)BCRYPT_CHAIN_MODE_GCM, sizeof(BCRYPT_CHAIN_MODE_GCM), 0) < 0) {
        goto cleanup;
    }
    if (BCryptGenerateSymmetricKey(hAes, &hKey, NULL, 0, (PUCHAR)key, VAULT_KEY_LEN, 0) < 0 || !hKey) {
        goto cleanup;
    }

    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO auth;
    BCRYPT_INIT_AUTH_MODE_INFO(auth);
    auth.pbNonce = (PUCHAR)nonce;
    auth.cbNonce = VAULT_NONCE_LEN;
    auth.pbAuthData = (PUCHAR)aad;
    auth.cbAuthData = aad_len;
    auth.pbTag = tag;
    auth.cbTag = VAULT_TAG_LEN;

    ULONG cbOut = 0;
    NTSTATUS st;
    if (encrypt) {
        st = BCryptEncrypt(hKey, (PUCHAR)in_buf, in_len, &auth, NULL, 0, out_buf, in_len, &cbOut, 0);
    } else {
        st = BCryptDecrypt(hKey, (PUCHAR)in_buf, in_len, &auth, NULL, 0, out_buf, in_len, &cbOut, 0);
    }
    ok = (st >= 0 && cbOut == in_len);

cleanup:
    if (hKey) BCryptDestroyKey(hKey);
    if (hAes) BCryptCloseAlgorithmProvider(hAes, 0);
    return ok;
}

void vault_get_default_path(WCHAR *out, size_t out_chars) {
    if (!out || out_chars == 0) return;
    out[0] = 0;
    WCHAR base[MAX_PATH] = {0};
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH) > 0) {
        WCHAR dir[MAX_PATH];
        _snwprintf(dir, MAX_PATH, L"%s\\4xBrowser", base);
        dir[MAX_PATH - 1] = 0;
        CreateDirectoryW(dir, NULL);
        _snwprintf(out, out_chars, L"%s\\vault.v1", dir);
        out[out_chars - 1] = 0;
    } else if (GetTempPathW(MAX_PATH, base) > 0) {
        _snwprintf(out, out_chars, L"%s4xBrowser_vault.v1", base);
        out[out_chars - 1] = 0;
    }
}

int vault_exists_at(const WCHAR *path) {
    if (!path || !path[0]) return 0;
    DWORD attr = GetFileAttributesW(path);
    return (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY));
}

int vault_exists(void) {
    WCHAR p[MAX_PATH];
    vault_get_default_path(p, MAX_PATH);
    return vault_exists_at(p);
}

int vault_is_unlocked(void) {
    return g_unlocked;
}

void vault_lock(void) {
    g_unlocked = 0;
    g_count = 0;
    SecureZeroMemory(g_key, sizeof(g_key));
    SecureZeroMemory(g_salt, sizeof(g_salt));
    SecureZeroMemory(g_entries, sizeof(g_entries));
}

int vault_save_at(const WCHAR *path) {
    if (!g_unlocked || !path || !path[0]) return 0;
    if (g_count < 0 || g_count > VAULT_MAX_ENTRIES) return 0;

    VaultHeader hdr;
    memset(&hdr, 0, sizeof(hdr));
    hdr.magic = VAULT_MAGIC;
    hdr.version = VAULT_VERSION;
    hdr.iters = VAULT_PBKDF2_ITERS;
    hdr.count = (uint32_t)g_count;
    memcpy(hdr.salt, g_salt, VAULT_SALT_LEN);
    if (BCryptGenRandom(NULL, hdr.nonce, VAULT_NONCE_LEN, BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0) {
        return 0;
    }

    ULONG pt_len = (ULONG)(hdr.count * (uint32_t)sizeof(VaultEntry));
    uint8_t dummy = 0;
    const uint8_t *pt = pt_len ? (const uint8_t *)g_entries : &dummy;
    uint8_t *ct = pt_len ? (uint8_t *)HeapAlloc(GetProcessHeap(), 0, pt_len) : &dummy;
    if (!ct) return 0;

    uint8_t tag[VAULT_TAG_LEN] = {0};
    int ok = aes_gcm_crypt(1, g_key, hdr.nonce, (const uint8_t *)&hdr, sizeof(hdr), pt, pt_len, ct, tag);
    if (!ok) {
        if (pt_len) HeapFree(GetProcessHeap(), 0, ct);
        return 0;
    }

    WCHAR tmp[MAX_PATH];
    _snwprintf(tmp, MAX_PATH, L"%s.tmp", path);
    tmp[MAX_PATH - 1] = 0;

    HANDLE hf = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_HIDDEN, NULL);
    if (hf == INVALID_HANDLE_VALUE) {
        if (pt_len) HeapFree(GetProcessHeap(), 0, ct);
        return 0;
    }

    DWORD wr = 0;
    int wr_ok = WriteFile(hf, &hdr, sizeof(hdr), &wr, NULL) && wr == sizeof(hdr);
    if (wr_ok) wr_ok = WriteFile(hf, tag, VAULT_TAG_LEN, &wr, NULL) && wr == VAULT_TAG_LEN;
    if (wr_ok && pt_len > 0) wr_ok = WriteFile(hf, ct, pt_len, &wr, NULL) && wr == pt_len;
    FlushFileBuffers(hf);
    CloseHandle(hf);

    if (pt_len) {
        SecureZeroMemory(ct, pt_len);
        HeapFree(GetProcessHeap(), 0, ct);
    }

    if (!wr_ok || !MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp);
        return 0;
    }
    return 1;
}

int vault_save(void) {
    WCHAR p[MAX_PATH];
    vault_get_default_path(p, MAX_PATH);
    return vault_save_at(p);
}

int vault_create_at(const WCHAR *path, const char *master_pw) {
    if (!path || !path[0] || !master_pw || strlen(master_pw) < VAULT_MIN_PW_LEN) return 0;

    vault_lock();
    if (BCryptGenRandom(NULL, g_salt, VAULT_SALT_LEN, BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0) {
        vault_lock();
        return 0;
    }
    if (!derive_key_pbkdf2(master_pw, g_salt, VAULT_PBKDF2_ITERS, g_key)) {
        vault_lock();
        return 0;
    }
    g_unlocked = 1;
    g_count = 0;
    if (!vault_save_at(path)) {
        vault_lock();
        return 0;
    }
    return 1;
}

int vault_create(const char *master_pw) {
    WCHAR p[MAX_PATH];
    vault_get_default_path(p, MAX_PATH);
    return vault_create_at(p, master_pw);
}

int vault_unlock_at(const WCHAR *path, const char *master_pw) {
    if (!path || !path[0] || !master_pw || !master_pw[0]) return 0;
    vault_lock();

    HANDLE hf = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (hf == INVALID_HANDLE_VALUE) return 0;

    LARGE_INTEGER fsz = {0};
    if (!GetFileSizeEx(hf, &fsz) || fsz.QuadPart < (LONGLONG)(sizeof(VaultHeader) + VAULT_TAG_LEN) ||
        fsz.QuadPart > 1024LL * 1024LL) {
        CloseHandle(hf);
        return 0;
    }

    VaultHeader hdr;
    uint8_t tag[VAULT_TAG_LEN];
    DWORD rd = 0;
    if (!ReadFile(hf, &hdr, sizeof(hdr), &rd, NULL) || rd != sizeof(hdr) ||
        !ReadFile(hf, tag, VAULT_TAG_LEN, &rd, NULL) || rd != VAULT_TAG_LEN) {
        CloseHandle(hf);
        return 0;
    }

    if (hdr.magic != VAULT_MAGIC || hdr.version != VAULT_VERSION ||
        hdr.iters < 10000U || hdr.count > VAULT_MAX_ENTRIES) {
        CloseHandle(hf);
        return 0;
    }

    ULONG ct_len = (ULONG)(hdr.count * (uint32_t)sizeof(VaultEntry));
    if ((LONGLONG)(sizeof(hdr) + VAULT_TAG_LEN + ct_len) != fsz.QuadPart) {
        CloseHandle(hf);
        return 0;
    }

    uint8_t dummy = 0;
    uint8_t *ct = ct_len ? (uint8_t *)HeapAlloc(GetProcessHeap(), 0, ct_len) : &dummy;
    if (!ct) {
        CloseHandle(hf);
        return 0;
    }
    if (ct_len > 0 && (!ReadFile(hf, ct, ct_len, &rd, NULL) || rd != ct_len)) {
        HeapFree(GetProcessHeap(), 0, ct);
        CloseHandle(hf);
        return 0;
    }
    CloseHandle(hf);

    uint8_t cand_key[VAULT_KEY_LEN] = {0};
    if (!derive_key_pbkdf2(master_pw, hdr.salt, hdr.iters, cand_key)) {
        SecureZeroMemory(cand_key, sizeof(cand_key));
        if (ct_len) HeapFree(GetProcessHeap(), 0, ct);
        return 0;
    }

    uint8_t *pt = ct_len ? (uint8_t *)g_entries : &dummy;
    int auth_ok = aes_gcm_crypt(0, cand_key, hdr.nonce, (const uint8_t *)&hdr, sizeof(hdr), ct, ct_len, pt, tag);
    if (ct_len) {
        SecureZeroMemory(ct, ct_len);
        HeapFree(GetProcessHeap(), 0, ct);
    }

    if (!auth_ok) {
        SecureZeroMemory(cand_key, sizeof(cand_key));
        SecureZeroMemory(g_entries, sizeof(g_entries));
        return -2; /* Authentication failure / wrong password */
    }

    memcpy(g_key, cand_key, VAULT_KEY_LEN);
    memcpy(g_salt, hdr.salt, VAULT_SALT_LEN);
    SecureZeroMemory(cand_key, sizeof(cand_key));
    g_count = (int)hdr.count;
    for (int i = 0; i < g_count; i++) {
        g_entries[i].site[sizeof(g_entries[i].site) - 1] = '\0';
        g_entries[i].user[sizeof(g_entries[i].user) - 1] = '\0';
        g_entries[i].pass[sizeof(g_entries[i].pass) - 1] = '\0';
    }
    g_unlocked = 1;
    return 1;
}

int vault_unlock(const char *master_pw) {
    WCHAR p[MAX_PATH];
    vault_get_default_path(p, MAX_PATH);
    return vault_unlock_at(p, master_pw);
}

int vault_count(void) {
    return g_unlocked ? g_count : 0;
}

const VaultEntry *vault_get(int idx) {
    if (!g_unlocked || idx < 0 || idx >= g_count) return NULL;
    return &g_entries[idx];
}

int vault_set_entry(int idx, const char *site, const char *user, const char *pass) {
    if (!g_unlocked || !site || !site[0] || !pass || !pass[0]) return 0;
    if (idx < 0) {
        for (int i = 0; i < g_count; i++) {
            if (_stricmp(g_entries[i].site, site) == 0 &&
                strcmp(g_entries[i].user, user ? user : "") == 0) {
                idx = i;
                break;
            }
        }
    }
    if (idx < 0) {
        if (g_count >= VAULT_MAX_ENTRIES) return 0;
        idx = g_count++;
    } else if (idx >= g_count) {
        return 0;
    }

    SecureZeroMemory(&g_entries[idx], sizeof(VaultEntry));
    lstrcpynA(g_entries[idx].site, site, sizeof(g_entries[idx].site));
    lstrcpynA(g_entries[idx].user, user ? user : "", sizeof(g_entries[idx].user));
    lstrcpynA(g_entries[idx].pass, pass, sizeof(g_entries[idx].pass));
    return 1;
}

int vault_delete_entry(int idx) {
    if (!g_unlocked || idx < 0 || idx >= g_count) return 0;
    if (idx + 1 < g_count) {
        memmove(&g_entries[idx], &g_entries[idx + 1], (size_t)(g_count - idx - 1) * sizeof(VaultEntry));
    }
    g_count--;
    SecureZeroMemory(&g_entries[g_count], sizeof(VaultEntry));
    return 1;
}

void vault_gen_password(char *out, size_t out_sz) {
    static const char upper[] = "ABCDEFGHJKLMNPQRSTUVWXYZ";
    static const char lower[] = "abcdefghijkmnopqrstuvwxyz";
    static const char digit[] = "23456789";
    static const char sym[]   = "!@#$%^&*-_=+";
    static const char all[]   = "ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz23456789!@#$%^&*-_=+";
    if (!out || out_sz < 16) return;

    size_t len = (out_sz > 21) ? 20 : (out_sz - 1);
    uint8_t rnd[64];
    const char *sets[4] = { upper, lower, digit, sym };
    size_t slens[4] = { sizeof(upper) - 1, sizeof(lower) - 1, sizeof(digit) - 1, sizeof(sym) - 1 };

    for (size_t i = 0; i < len; i++) {
        uint8_t b = 0;
        const char *pool = (i < 4) ? sets[i] : all;
        size_t plen = (i < 4) ? slens[i] : (sizeof(all) - 1);
        uint32_t limit = (uint32_t)(256 - (256 % plen));
        do {
            BCryptGenRandom(NULL, &b, 1, BCRYPT_USE_SYSTEM_PREFERRED_RNG);
        } while (b >= limit);
        out[i] = pool[b % plen];
    }
    /* Fisher-Yates shuffle using CSPRNG */
    if (BCryptGenRandom(NULL, rnd, (ULONG)len, BCRYPT_USE_SYSTEM_PREFERRED_RNG) >= 0) {
        for (size_t i = len - 1; i > 0; i--) {
            size_t j = rnd[i] % (i + 1);
            char tmp = out[i];
            out[i] = out[j];
            out[j] = tmp;
        }
    }
    SecureZeroMemory(rnd, sizeof(rnd));
    out[len] = '\0';
}
