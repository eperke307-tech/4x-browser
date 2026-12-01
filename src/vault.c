#include "browser.h"
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include <bcrypt.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#endif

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

static int rng_bytes(uint8_t *buf, size_t len) {
#ifdef _WIN32
    return BCryptGenRandom(NULL, buf, (ULONG)len, BCRYPT_USE_SYSTEM_PREFERRED_RNG) >= 0;
#else
    return RAND_bytes(buf, (int)len) == 1;
#endif
}

static int derive_key_pbkdf2(const char *pw, const uint8_t *salt, uint32_t iters, uint8_t *out_key) {
    if (!pw || !salt || !out_key) return 0;
#ifdef _WIN32
    BCRYPT_ALG_HANDLE hPrf = NULL;
    NTSTATUS st = BCryptOpenAlgorithmProvider(&hPrf, BCRYPT_SHA256_ALGORITHM, NULL, BCRYPT_ALG_HANDLE_HMAC_FLAG);
    if (st < 0 || !hPrf) return 0;
    st = BCryptDeriveKeyPBKDF2(
        hPrf, (PUCHAR)pw, (ULONG)strlen(pw), (PUCHAR)salt, VAULT_SALT_LEN,
        (ULONGLONG)iters, out_key, VAULT_KEY_LEN, 0
    );
    BCryptCloseAlgorithmProvider(hPrf, 0);
    return st >= 0;
#else
    return PKCS5_PBKDF2_HMAC(pw, (int)strlen(pw), salt, (int)VAULT_SALT_LEN,
                             (int)iters, EVP_sha256(), (int)VAULT_KEY_LEN, out_key) == 1;
#endif
}

static int aes_gcm_crypt(
    int encrypt,
    const uint8_t *key,
    const uint8_t *nonce,
    const uint8_t *aad, uint32_t aad_len,
    const uint8_t *in_buf, uint32_t in_len,
    uint8_t *out_buf,
    uint8_t *tag)
{
#ifdef _WIN32
    BCRYPT_ALG_HANDLE hAes = NULL;
    BCRYPT_KEY_HANDLE hKey = NULL;
    int ok = 0;

    if (BCryptOpenAlgorithmProvider(&hAes, BCRYPT_AES_ALGORITHM, NULL, 0) < 0 || !hAes) return 0;
    if (BCryptSetProperty(hAes, BCRYPT_CHAINING_MODE,
            (PUCHAR)BCRYPT_CHAIN_MODE_GCM, sizeof(BCRYPT_CHAIN_MODE_GCM), 0) < 0) goto cleanup;
    if (BCryptGenerateSymmetricKey(hAes, &hKey, NULL, 0, (PUCHAR)key, VAULT_KEY_LEN, 0) < 0 || !hKey) goto cleanup;

    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO auth;
    BCRYPT_INIT_AUTH_MODE_INFO(auth);
    auth.pbNonce = (PUCHAR)nonce;
    auth.cbNonce = VAULT_NONCE_LEN;
    auth.pbAuthData = (PUCHAR)aad;
    auth.cbAuthData = aad_len;
    auth.pbTag = tag;
    auth.cbTag = VAULT_TAG_LEN;

    ULONG cbOut = 0;
    NTSTATUS st = encrypt
        ? BCryptEncrypt(hKey, (PUCHAR)in_buf, in_len, &auth, NULL, 0, out_buf, in_len, &cbOut, 0)
        : BCryptDecrypt(hKey, (PUCHAR)in_buf, in_len, &auth, NULL, 0, out_buf, in_len, &cbOut, 0);
    ok = (st >= 0 && cbOut == in_len);

cleanup:
    if (hKey) BCryptDestroyKey(hKey);
    if (hAes) BCryptCloseAlgorithmProvider(hAes, 0);
    return ok;
#else
    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    if (!ctx) return 0;
    int ok = 0, len = 0, total = 0;

    if (encrypt) {
        if (EVP_EncryptInit_ex(ctx, EVP_aes_256_gcm(), NULL, NULL, NULL) != 1) goto done;
        if (EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, VAULT_NONCE_LEN, NULL) != 1) goto done;
        if (EVP_EncryptInit_ex(ctx, NULL, NULL, key, nonce) != 1) goto done;
        if (aad_len > 0 && EVP_EncryptUpdate(ctx, NULL, &len, aad, (int)aad_len) != 1) goto done;
        len = 0;
        if (in_len > 0 && EVP_EncryptUpdate(ctx, out_buf, &len, in_buf, (int)in_len) != 1) goto done;
        total = len;
        len = 0;
        if (EVP_EncryptFinal_ex(ctx, out_buf + total, &len) != 1) goto done;
        total += len;
        if (EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_GET_TAG, VAULT_TAG_LEN, tag) != 1) goto done;
        ok = ((uint32_t)total == in_len);
    } else {
        if (EVP_DecryptInit_ex(ctx, EVP_aes_256_gcm(), NULL, NULL, NULL) != 1) goto done;
        if (EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, VAULT_NONCE_LEN, NULL) != 1) goto done;
        if (EVP_DecryptInit_ex(ctx, NULL, NULL, key, nonce) != 1) goto done;
        if (aad_len > 0 && EVP_DecryptUpdate(ctx, NULL, &len, aad, (int)aad_len) != 1) goto done;
        len = 0;
        if (in_len > 0 && EVP_DecryptUpdate(ctx, out_buf, &len, in_buf, (int)in_len) != 1) goto done;
        total = len;
        len = 0;
        if (EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_TAG, VAULT_TAG_LEN, tag) != 1) goto done;
        if (EVP_DecryptFinal_ex(ctx, out_buf + total, &len) <= 0) goto done;
        total += len;
        ok = ((uint32_t)total == in_len);
    }
done:
    EVP_CIPHER_CTX_free(ctx);
    return ok;
#endif
}

#ifndef _WIN32
static void mkdir_p_0700(const char *path) {
    char tmp[512];
    x_strcpy(tmp, path, sizeof(tmp));
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            mkdir(tmp, 0700);
            *p = '/';
        }
    }
    mkdir(tmp, 0700);
}
#endif

void vault_get_default_path(char *out, size_t out_chars) {
    if (!out || out_chars == 0) return;
    out[0] = '\0';
#ifdef _WIN32
    WCHAR base[MAX_PATH] = {0};
    WCHAR wpath[MAX_PATH] = {0};
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH) > 0) {
        WCHAR dir[MAX_PATH];
        _snwprintf(dir, MAX_PATH, L"%s\\4xBrowser", base);
        dir[MAX_PATH - 1] = 0;
        CreateDirectoryW(dir, NULL);
        _snwprintf(wpath, MAX_PATH, L"%s\\vault.v1", dir);
        wpath[MAX_PATH - 1] = 0;
    } else if (GetTempPathW(MAX_PATH, base) > 0) {
        _snwprintf(wpath, MAX_PATH, L"%s4xBrowser_vault.v1", base);
        wpath[MAX_PATH - 1] = 0;
    }
    if (wpath[0]) {
        WideCharToMultiByte(CP_UTF8, 0, wpath, -1, out, (int)out_chars, NULL, NULL);
    }
#elif defined(__APPLE__)
    const char *home = getenv("HOME");
    if (home && home[0]) {
        char dir[512];
        snprintf(dir, sizeof(dir), "%s/Library/Application Support/4xBrowser", home);
        mkdir_p_0700(dir);
        snprintf(out, out_chars, "%s/vault.v1", dir);
        out[out_chars - 1] = '\0';
    }
#else
    const char *xdg = getenv("XDG_DATA_HOME");
    const char *home = getenv("HOME");
    char dir[512] = {0};
    if (xdg && xdg[0]) {
        snprintf(dir, sizeof(dir), "%s/4xBrowser", xdg);
    } else if (home && home[0]) {
        snprintf(dir, sizeof(dir), "%s/.local/share/4xBrowser", home);
    }
    if (dir[0]) {
        mkdir_p_0700(dir);
        snprintf(out, out_chars, "%s/vault.v1", dir);
        out[out_chars - 1] = '\0';
    }
#endif
}

int vault_exists_at(const char *path) {
    if (!path || !path[0]) return 0;
#ifdef _WIN32
    WCHAR wp[MAX_PATH];
    if (MultiByteToWideChar(CP_UTF8, 0, path, -1, wp, MAX_PATH) <= 0) return 0;
    DWORD attr = GetFileAttributesW(wp);
    return (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY));
#else
    struct stat st;
    return (stat(path, &st) == 0 && S_ISREG(st.st_mode));
#endif
}

int vault_exists(void) {
    char p[512];
    vault_get_default_path(p, sizeof(p));
    return vault_exists_at(p);
}

int vault_is_unlocked(void) {
    return g_unlocked;
}

void vault_lock(void) {
    g_unlocked = 0;
    g_count = 0;
    x_secure_zero(g_key, sizeof(g_key));
    x_secure_zero(g_salt, sizeof(g_salt));
    x_secure_zero(g_entries, sizeof(g_entries));
}

int vault_save_at(const char *path) {
    if (!g_unlocked || !path || !path[0]) return 0;
    if (g_count < 0 || g_count > VAULT_MAX_ENTRIES) return 0;

    VaultHeader hdr;
    memset(&hdr, 0, sizeof(hdr));
    hdr.magic = VAULT_MAGIC;
    hdr.version = VAULT_VERSION;
    hdr.iters = VAULT_PBKDF2_ITERS;
    hdr.count = (uint32_t)g_count;
    memcpy(hdr.salt, g_salt, VAULT_SALT_LEN);
    if (!rng_bytes(hdr.nonce, VAULT_NONCE_LEN)) return 0;

    uint32_t pt_len = (uint32_t)(hdr.count * (uint32_t)sizeof(VaultEntry));
    uint8_t dummy = 0;
    const uint8_t *pt = pt_len ? (const uint8_t *)g_entries : &dummy;
    uint8_t *ct = pt_len ? (uint8_t *)x_alloc(pt_len) : &dummy;
    if (!ct) return 0;

    uint8_t tag[VAULT_TAG_LEN] = {0};
    int ok = aes_gcm_crypt(1, g_key, hdr.nonce, (const uint8_t *)&hdr, (uint32_t)sizeof(hdr), pt, pt_len, ct, tag);
    if (!ok) {
        if (pt_len) x_free(ct);
        return 0;
    }

#ifdef _WIN32
    WCHAR wp[MAX_PATH], wtmp[MAX_PATH];
    if (MultiByteToWideChar(CP_UTF8, 0, path, -1, wp, MAX_PATH) <= 0) {
        if (pt_len) x_free(ct);
        return 0;
    }
    _snwprintf(wtmp, MAX_PATH, L"%s.tmp", wp);
    wtmp[MAX_PATH - 1] = 0;

    HANDLE hf = CreateFileW(wtmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_HIDDEN, NULL);
    if (hf == INVALID_HANDLE_VALUE) {
        if (pt_len) x_free(ct);
        return 0;
    }
    DWORD wr = 0;
    int wr_ok = WriteFile(hf, &hdr, sizeof(hdr), &wr, NULL) && wr == sizeof(hdr);
    if (wr_ok) wr_ok = WriteFile(hf, tag, VAULT_TAG_LEN, &wr, NULL) && wr == VAULT_TAG_LEN;
    if (wr_ok && pt_len > 0) wr_ok = WriteFile(hf, ct, pt_len, &wr, NULL) && wr == pt_len;
    FlushFileBuffers(hf);
    CloseHandle(hf);
    if (pt_len) {
        x_secure_zero(ct, pt_len);
        x_free(ct);
    }
    if (!wr_ok || !MoveFileExW(wtmp, wp, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(wtmp);
        return 0;
    }
#else
    char tmp[528];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0) {
        if (pt_len) x_free(ct);
        return 0;
    }
    int wr_ok = (write(fd, &hdr, sizeof(hdr)) == (ssize_t)sizeof(hdr)) &&
                (write(fd, tag, VAULT_TAG_LEN) == (ssize_t)VAULT_TAG_LEN) &&
                (pt_len == 0 || write(fd, ct, pt_len) == (ssize_t)pt_len);
    fsync(fd);
    close(fd);
    if (pt_len) {
        x_secure_zero(ct, pt_len);
        x_free(ct);
    }
    if (!wr_ok || rename(tmp, path) != 0) {
        unlink(tmp);
        return 0;
    }
#endif
    return 1;
}

int vault_save(void) {
    char p[512];
    vault_get_default_path(p, sizeof(p));
    return vault_save_at(p);
}

int vault_create_at(const char *path, const char *master_pw) {
    if (!path || !path[0] || !master_pw || strlen(master_pw) < VAULT_MIN_PW_LEN) return 0;

    vault_lock();
    if (!rng_bytes(g_salt, VAULT_SALT_LEN)) { vault_lock(); return 0; }
    if (!derive_key_pbkdf2(master_pw, g_salt, VAULT_PBKDF2_ITERS, g_key)) { vault_lock(); return 0; }
    g_unlocked = 1;
    g_count = 0;
    if (!vault_save_at(path)) { vault_lock(); return 0; }
    return 1;
}

int vault_create(const char *master_pw) {
    char p[512];
    vault_get_default_path(p, sizeof(p));
    return vault_create_at(p, master_pw);
}

int vault_unlock_at(const char *path, const char *master_pw) {
    if (!path || !path[0] || !master_pw || !master_pw[0]) return 0;
    vault_lock();

    FILE *fp = NULL;
#ifdef _WIN32
    WCHAR wp[MAX_PATH];
    if (MultiByteToWideChar(CP_UTF8, 0, path, -1, wp, MAX_PATH) <= 0) return 0;
    fp = _wfopen(wp, L"rb");
#else
    fp = fopen(path, "rb");
#endif
    if (!fp) return 0;

    fseek(fp, 0, SEEK_END);
    long fsz = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (fsz < (long)(sizeof(VaultHeader) + VAULT_TAG_LEN) || fsz > 1024L * 1024L) {
        fclose(fp);
        return 0;
    }

    VaultHeader hdr;
    uint8_t tag[VAULT_TAG_LEN];
    if (fread(&hdr, 1, sizeof(hdr), fp) != sizeof(hdr) ||
        fread(tag, 1, VAULT_TAG_LEN, fp) != VAULT_TAG_LEN) {
        fclose(fp);
        return 0;
    }
    if (hdr.magic != VAULT_MAGIC || hdr.version != VAULT_VERSION ||
        hdr.iters < 10000U || hdr.count > VAULT_MAX_ENTRIES) {
        fclose(fp);
        return 0;
    }

    uint32_t ct_len = (uint32_t)(hdr.count * (uint32_t)sizeof(VaultEntry));
    if ((long)(sizeof(hdr) + VAULT_TAG_LEN + ct_len) != fsz) {
        fclose(fp);
        return 0;
    }

    uint8_t dummy = 0;
    uint8_t *ct = ct_len ? (uint8_t *)x_alloc(ct_len) : &dummy;
    if (!ct) { fclose(fp); return 0; }
    if (ct_len > 0 && fread(ct, 1, ct_len, fp) != ct_len) {
        x_free(ct);
        fclose(fp);
        return 0;
    }
    fclose(fp);

    uint8_t cand_key[VAULT_KEY_LEN] = {0};
    if (!derive_key_pbkdf2(master_pw, hdr.salt, hdr.iters, cand_key)) {
        x_secure_zero(cand_key, sizeof(cand_key));
        if (ct_len) x_free(ct);
        return 0;
    }

    uint8_t *pt = ct_len ? (uint8_t *)g_entries : &dummy;
    int auth_ok = aes_gcm_crypt(0, cand_key, hdr.nonce, (const uint8_t *)&hdr, (uint32_t)sizeof(hdr), ct, ct_len, pt, tag);
    if (ct_len) {
        x_secure_zero(ct, ct_len);
        x_free(ct);
    }

    if (!auth_ok) {
        x_secure_zero(cand_key, sizeof(cand_key));
        x_secure_zero(g_entries, sizeof(g_entries));
        return -2;
    }

    memcpy(g_key, cand_key, VAULT_KEY_LEN);
    memcpy(g_salt, hdr.salt, VAULT_SALT_LEN);
    x_secure_zero(cand_key, sizeof(cand_key));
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
    char p[512];
    vault_get_default_path(p, sizeof(p));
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
            if (x_stricmp(g_entries[i].site, site) == 0 &&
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

    x_secure_zero(&g_entries[idx], sizeof(VaultEntry));
    x_strcpy(g_entries[idx].site, site, sizeof(g_entries[idx].site));
    x_strcpy(g_entries[idx].user, user ? user : "", sizeof(g_entries[idx].user));
    x_strcpy(g_entries[idx].pass, pass, sizeof(g_entries[idx].pass));
    return 1;
}

int vault_delete_entry(int idx) {
    if (!g_unlocked || idx < 0 || idx >= g_count) return 0;
    if (idx + 1 < g_count) {
        memmove(&g_entries[idx], &g_entries[idx + 1], (size_t)(g_count - idx - 1) * sizeof(VaultEntry));
    }
    g_count--;
    x_secure_zero(&g_entries[g_count], sizeof(VaultEntry));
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
    const char *sets[4] = { upper, lower, digit, sym };
    size_t slens[4] = { sizeof(upper) - 1, sizeof(lower) - 1, sizeof(digit) - 1, sizeof(sym) - 1 };

    for (size_t i = 0; i < len; i++) {
        uint8_t b = 0;
        const char *pool = (i < 4) ? sets[i] : all;
        size_t plen = (i < 4) ? slens[i] : (sizeof(all) - 1);
        uint32_t limit = (uint32_t)(256 - (256 % plen));
        do { rng_bytes(&b, 1); } while (b >= limit);
        out[i] = pool[b % plen];
    }
    for (size_t i = len - 1; i > 0; i--) {
        uint8_t b = 0;
        uint32_t limit = (uint32_t)(256 - (256 % (i + 1)));
        do { rng_bytes(&b, 1); } while (b >= limit);
        size_t j = b % (i + 1);
        char tmp = out[i]; out[i] = out[j]; out[j] = tmp;
    }
    out[len] = '\0';
}
