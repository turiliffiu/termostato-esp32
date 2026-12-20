#include "auth_store.h"
#include <string.h>
#include "esp_log.h"
#include "esp_random.h"
#include "mbedtls/platform_util.h"
#include "mbedtls/sha256.h"
#include "nvs.h"

static const char *TAG = "auth_store";

#define NS       "auth"
#define SALT_LEN 16
#define HASH_LEN 32
#define ITER     10000

/* Il server HTTP gestisce una richiesta alla volta: niente mutex. */
static int s_has = -1;
static uint8_t s_nonce[16];
static bool s_nonce_ok;
static uint8_t s_fast[HASH_LEN];
static bool s_fast_ok;

static void sha256_parts(const uint8_t *a, size_t la, const uint8_t *b, size_t lb, uint8_t out[HASH_LEN])
{
    mbedtls_sha256_context ctx;
    mbedtls_sha256_init(&ctx);
    mbedtls_sha256_starts(&ctx, 0);
    if (la) mbedtls_sha256_update(&ctx, a, la);
    if (lb) mbedtls_sha256_update(&ctx, b, lb);
    mbedtls_sha256_finish(&ctx, out);
    mbedtls_sha256_free(&ctx);
}

/* h0 = SHA256(salt || pass); hi = SHA256(h(i-1) || salt || pass) */
static void kdf(const char *pass, const uint8_t *salt, uint8_t out[HASH_LEN])
{
    size_t pl = strlen(pass);
    uint8_t sp[SALT_LEN + AUTH_PASS_MAX];
    memcpy(sp, salt, SALT_LEN);
    memcpy(sp + SALT_LEN, pass, pl);
    sha256_parts(sp, SALT_LEN + pl, NULL, 0, out);
    for (int i = 1; i < ITER; i++) {
        sha256_parts(out, HASH_LEN, sp, SALT_LEN + pl, out);
    }
    mbedtls_platform_zeroize(sp, sizeof sp);
}

static bool ct_eq(const uint8_t *a, const uint8_t *b, size_t n)
{
    unsigned char d = 0;
    for (size_t i = 0; i < n; i++) {
        d |= (unsigned char)(a[i] ^ b[i]);
    }
    return d == 0;
}

static void fast_hash(const char *pass, uint8_t out[HASH_LEN])
{
    if (!s_nonce_ok) {
        esp_fill_random(s_nonce, sizeof s_nonce);
        s_nonce_ok = true;
    }
    sha256_parts(s_nonce, sizeof s_nonce, (const uint8_t *)pass, strlen(pass), out);
}

bool auth_store_pass_valid(const char *pass)
{
    if (!pass) {
        return false;
    }
    size_t n = strlen(pass);
    if (n < AUTH_PASS_MIN || n > AUTH_PASS_MAX) {
        return false;
    }
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)pass[i];
        if (c < 0x20 || c > 0x7e) {
            return false;
        }
    }
    return true;
}

bool auth_store_has(void)
{
    if (s_has < 0) {
        s_has = 0;
        nvs_handle_t h;
        if (nvs_open(NS, NVS_READONLY, &h) == ESP_OK) {
            uint8_t set = 0;
            if (nvs_get_u8(h, "set", &set) == ESP_OK && set == 1) {
                s_has = 1;
            }
            nvs_close(h);
        }
    }
    return s_has == 1;
}

bool auth_store_verify(const char *pass)
{
    if (!pass || strlen(pass) > AUTH_PASS_MAX || !auth_store_has()) {
        return false;
    }
    uint8_t cand[HASH_LEN];
    if (s_fast_ok) {
        fast_hash(pass, cand);
        bool ok = ct_eq(cand, s_fast, HASH_LEN);
        mbedtls_platform_zeroize(cand, sizeof cand);
        if (ok) {
            return true;
        }
    }
    uint8_t salt[SALT_LEN], stored[HASH_LEN];
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) {
        return false;
    }
    size_t ls = sizeof salt, lh = sizeof stored;
    bool got = nvs_get_blob(h, "salt", salt, &ls) == ESP_OK && ls == SALT_LEN &&
               nvs_get_blob(h, "hash", stored, &lh) == ESP_OK && lh == HASH_LEN;
    nvs_close(h);
    if (!got) {
        return false;
    }
    kdf(pass, salt, cand);
    bool ok = ct_eq(cand, stored, HASH_LEN);
    mbedtls_platform_zeroize(cand, sizeof cand);
    if (ok) {
        fast_hash(pass, s_fast);
        s_fast_ok = true;
    }
    return ok;
}

esp_err_t auth_store_set(const char *pass)
{
    if (!auth_store_pass_valid(pass)) {
        return ESP_ERR_INVALID_ARG;
    }
    uint8_t salt[SALT_LEN], hash[HASH_LEN];
    esp_fill_random(salt, sizeof salt);
    kdf(pass, salt, hash);
    nvs_handle_t h;
    esp_err_t e = nvs_open(NS, NVS_READWRITE, &h);
    if (e != ESP_OK) {
        return e;
    }
    e = nvs_set_blob(h, "salt", salt, sizeof salt);
    if (e == ESP_OK) e = nvs_set_blob(h, "hash", hash, sizeof hash);
    if (e == ESP_OK) e = nvs_set_u8(h, "set", 1);
    if (e == ESP_OK) e = nvs_commit(h);
    nvs_close(h);
    mbedtls_platform_zeroize(hash, sizeof hash);
    if (e == ESP_OK) {
        s_has = 1;
        s_fast_ok = false;
        ESP_LOGI(TAG, "password amministratore salvata");
    }
    return e;
}

esp_err_t auth_store_clear(void)
{
    nvs_handle_t h;
    esp_err_t e = nvs_open(NS, NVS_READWRITE, &h);
    if (e != ESP_OK) {
        return e;
    }
    e = nvs_erase_all(h);
    if (e == ESP_OK) e = nvs_commit(h);
    nvs_close(h);
    if (e == ESP_OK) {
        s_has = 0;
        s_fast_ok = false;
    }
    return e;
}
