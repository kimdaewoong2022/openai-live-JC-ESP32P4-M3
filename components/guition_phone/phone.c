#include "guition_phone.h"
#include "certificate.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "esp_https_server.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mbedtls/constant_time.h"

extern const uint8_t html_start[] asm("_binary_setup_html_start");
extern const uint8_t html_end[] asm("_binary_setup_html_end");
extern const uint8_t js_start[] asm("_binary_setup_js_start");
extern const uint8_t js_end[] asm("_binary_setup_js_end");

enum { TOKEN_LENGTH = 32, SESSION_SECONDS = 300, KEY_MIN = 16, KEY_MAX = 511 };
typedef struct {
    esp_ip4_addr_t ip;
    char host[16], origin[24];
} endpoint_t;

// One worker owns the server, one HTTPS task handles requests. The UI can
// revoke a session immediately, even during a handshake or certificate setup.
// No flash, network or blocking calls under this lock.
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static bool running;
static uint32_t generation;
static guition_phone_t view;
static int64_t deadline;
static char pending[KEY_MAX + 1];

static void clear_locked(phone_state_t next)
{
    explicit_bzero(pending, sizeof pending);
    explicit_bzero(&view, sizeof view);
    view.state = next;
    deadline = 0;
}

static void expire_locked(int64_t now)
{
    if (deadline && now >= deadline) clear_locked(PHONE_EXPIRED);
}

void guition_phone_cancel(void)
{
    portENTER_CRITICAL(&lock);
    ++generation;
    clear_locked(PHONE_IDLE);
    portEXIT_CRITICAL(&lock);
}

bool guition_phone_snapshot(guition_phone_t *out)
{
    if (!out) return false;
    int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&lock);
    expire_locked(now);
    if (view.state == PHONE_READY)
        view.seconds = (unsigned)((deadline - now + 999999) / 1000000);
    bool changed = memcmp(out, &view, sizeof view) != 0;
    if (changed) *out = view;
    portEXIT_CRITICAL(&lock);
    return changed;
}

bool guition_phone_take(char out[512])
{
    if (!out) return false;
    int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&lock);
    expire_locked(now);
    bool ready = view.state == PHONE_PENDING;
    if (ready) {
        memcpy(out, pending, sizeof pending);
        clear_locked(PHONE_IDLE);
    }
    portEXIT_CRITICAL(&lock);
    return ready;
}

static esp_ip4_addr_t station_ip(void)
{
    esp_netif_t *sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    esp_netif_ip_info_t ip;
    if (!sta || !esp_netif_is_netif_up(sta) || esp_netif_get_ip_info(sta, &ip) != ESP_OK)
        return (esp_ip4_addr_t){0};
    return ip.ip;
}

static bool header_is(httpd_req_t *req, const char *field, const char *expected)
{
    char value[40];
    return httpd_req_get_hdr_value_str(req, field, value, sizeof value) == ESP_OK &&
           strcmp(value, expected) == 0;
}

static bool request_allowed(httpd_req_t *req)
{
    const endpoint_t *ep = req->user_ctx;
    if (station_ip().addr != ep->ip.addr || !header_is(req, "Host", ep->host)) return false;
    int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&lock);
    expire_locked(now);
    bool active = view.state == PHONE_READY;
    portEXIT_CRITICAL(&lock);
    return active;
}

static void headers(httpd_req_t *req)
{
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "Referrer-Policy", "same-origin");
    httpd_resp_set_hdr(req, "X-Content-Type-Options", "nosniff");
    httpd_resp_set_hdr(req, "Cross-Origin-Resource-Policy", "same-origin");
    httpd_resp_set_hdr(req, "Content-Security-Policy",
                       "default-src 'none'; script-src 'self'; style-src 'unsafe-inline'; "
                       "connect-src 'self'; img-src data:; form-action 'none'; "
                       "base-uri 'none'; frame-ancestors 'none'");
}

static esp_err_t reject(httpd_req_t *req)
{
    headers(req);
    httpd_resp_set_status(req, "403 Forbidden");
    httpd_resp_send(req, NULL, 0);
    return ESP_FAIL; // close the connection, including any unconsumed body
}

static esp_err_t page(httpd_req_t *req)
{
    if (!request_allowed(req) || req->content_len) return reject(req);
    bool script = !strcmp(req->uri, "/setup.js");
    if (!script && strcmp(req->uri, "/")) return reject(req);
    headers(req);
    httpd_resp_set_type(req, script ? "text/javascript; charset=utf-8" : "text/html; charset=utf-8");
    if (script) return httpd_resp_send(req, (const char *)js_start, js_end - js_start);
    return httpd_resp_send(req, (const char *)html_start, html_end - html_start);
}

// The browser extracts the token from the URL fragment. Neither token nor
// key ever appears in the HTTP request target, request headers, or response.
// /session checks the token before enabling the form; only /key consumes it.
static esp_err_t submit(httpd_req_t *req)
{
    const endpoint_t *ep = req->user_ctx;
    bool put_key = !strcmp(req->uri, "/key");
    size_t n = req->content_len;
    if ((!put_key && strcmp(req->uri, "/session")) ||
        (put_key ? n < TOKEN_LENGTH + KEY_MIN || n > TOKEN_LENGTH + KEY_MAX : n != TOKEN_LENGTH) ||
        !request_allowed(req) || !header_is(req, "Origin", ep->origin) ||
        !header_is(req, "Content-Type", "application/octet-stream"))
        return reject(req);

    char body[TOKEN_LENGTH + KEY_MAX];
    unsigned remaining = 0;
    size_t pos = 0;
    int64_t limit = esp_timer_get_time() + 5000000;
    while (pos < n) {
        int received = httpd_req_recv(req, body + pos, n - pos);
        if (received <= 0 || esp_timer_get_time() >= limit) goto cleanup;
        pos += received;
    }
    for (size_t i = TOKEN_LENGTH; i < n; ++i)
        if (body[i] < '!' || body[i] > '~') goto cleanup;

    if (station_ip().addr != ep->ip.addr) goto cleanup;
    int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&lock);
    expire_locked(now);
    if (view.state == PHONE_READY &&
        !mbedtls_ct_memcmp(view.url + strlen(view.url) - TOKEN_LENGTH, body, TOKEN_LENGTH)) {
        remaining = (unsigned)((deadline - now + 999999) / 1000000);
        if (put_key) {
            clear_locked(PHONE_PENDING);
            memcpy(pending, body + TOKEN_LENGTH, n - TOKEN_LENGTH);
            deadline = now + 60000000; // even an unclaimed submission is short-lived
        }
    }
    portEXIT_CRITICAL(&lock);
cleanup:
    explicit_bzero(body, sizeof body);
    if (!remaining) return reject(req);
    headers(req);
    httpd_resp_set_type(req, "text/plain");
    if (put_key) {
        httpd_resp_set_status(req, "202 Accepted");
        return httpd_resp_send(req, NULL, 0);
    }
    char response[16];
    snprintf(response, sizeof response, "%u", remaining);
    return httpd_resp_sendstr(req, response);
}

static bool launch(httpd_handle_t *server, endpoint_t *ep, guition_phone_t *ready)
{
    ep->ip = station_ip();
    if (!ep->ip.addr) return false;
    snprintf(ep->host, sizeof ep->host, IPSTR, IP2STR(&ep->ip));
    snprintf(ep->origin, sizeof ep->origin, "https://%s", ep->host);

    phone_identity_t id = {0};
    if (!phone_identity_generate(&id, ready->fingerprint, (const uint8_t *)&ep->ip.addr))
        return false;
    httpd_ssl_config_t cfg = HTTPD_SSL_CONFIG_DEFAULT();
    cfg.httpd.stack_size = 12288;
    cfg.httpd.max_req_hdr_len = 3072;
    cfg.httpd.max_open_sockets = 3;
    cfg.httpd.recv_wait_timeout = 4;
    cfg.httpd.send_wait_timeout = 4;
    cfg.tls_handshake_timeout_ms = 5000;
    cfg.servercert = id.cert + sizeof id.cert - id.cert_size;
    cfg.servercert_len = id.cert_size;
    cfg.prvtkey_pem = id.key + sizeof id.key - id.key_size;
    cfg.prvtkey_len = id.key_size;
    // The HTTPS server copies DER material into its transport context.
    esp_err_t err = httpd_ssl_start(server, &cfg);
    explicit_bzero(&id, sizeof id);
    if (err != ESP_OK) return false;
    const httpd_uri_t routes[] = {
        {.uri = "/", .method = HTTP_GET, .handler = page, .user_ctx = ep},
        {.uri = "/setup.js", .method = HTTP_GET, .handler = page, .user_ctx = ep},
        {.uri = "/session", .method = HTTP_POST, .handler = submit, .user_ctx = ep},
        {.uri = "/key", .method = HTTP_POST, .handler = submit, .user_ctx = ep},
    };
    for (size_t i = 0; i < sizeof routes / sizeof routes[0]; ++i)
        if (httpd_register_uri_handler(*server, &routes[i]) != ESP_OK) return false;
    if (station_ip().addr != ep->ip.addr) return false;

    uint8_t nonce[16];
    esp_fill_random(nonce, sizeof nonce);
    int p = snprintf(ready->url, sizeof ready->url, "%s/#", ep->origin);
    static const char hex[] = "0123456789abcdef";
    for (size_t i = 0; i < sizeof nonce; ++i) {
        ready->url[p++] = hex[nonce[i] >> 4];
        ready->url[p++] = hex[nonce[i] & 15];
    }
    ready->url[p] = 0;
    explicit_bzero(nonce, sizeof nonce);
    ready->state = PHONE_READY;
    ready->seconds = SESSION_SECONDS;
    return true;
}

static void worker(void *unused)
{
    (void)unused;
    for (;;) {
        portENTER_CRITICAL(&lock);
        bool start = view.state == PHONE_STARTING;
        uint32_t ticket = generation;
        if (!start) running = false;
        portEXIT_CRITICAL(&lock);
        if (!start) break;

        endpoint_t endpoint;
        httpd_handle_t server = NULL;
        guition_phone_t ready = {0};
        bool ok = launch(&server, &endpoint, &ready);
        int64_t now = esp_timer_get_time();
        portENTER_CRITICAL(&lock);
        if (generation == ticket) {
            if (ok) {
                view = ready;
                deadline = now + SESSION_SECONDS * 1000000LL;
            } else {
                clear_locked(PHONE_FAILED);
            }
        }
        portEXIT_CRITICAL(&lock);
        explicit_bzero(&ready, sizeof ready);

        // A cancel/restart can arrive while SSL is stopping: generation keeps
        // an older server from publishing credentials into the newer session.
        for (;;) {
            bool online = ok && station_ip().addr == endpoint.ip.addr;
            now = esp_timer_get_time();
            portENTER_CRITICAL(&lock);
            if (generation == ticket) {
                expire_locked(now);
                if (!online && view.state == PHONE_READY) clear_locked(PHONE_FAILED);
            }
            bool listen = generation == ticket && view.state == PHONE_READY;
            bool waiting = generation == ticket && view.state == PHONE_PENDING;
            portEXIT_CRITICAL(&lock);
            if (!listen && server) {
                if (httpd_ssl_stop(server) == ESP_OK) server = NULL;
            }
            if (!server && !waiting) break;
            vTaskDelay(pdMS_TO_TICKS(100));
        }
    }
    vTaskDelete(NULL);
}

esp_err_t guition_phone_start(void)
{
    portENTER_CRITICAL(&lock);
    bool busy = view.state == PHONE_STARTING || view.state == PHONE_READY ||
                view.state == PHONE_PENDING;
    bool create = !running;
    if (!busy) {
        ++generation;
        clear_locked(PHONE_STARTING);
        running = true;
    }
    portEXIT_CRITICAL(&lock);
    if (busy) return ESP_ERR_INVALID_STATE;
    if (create && xTaskCreate(worker, "key_setup", 12288, NULL, 4, NULL) != pdPASS) {
        portENTER_CRITICAL(&lock);
        running = false;
        clear_locked(PHONE_FAILED);
        portEXIT_CRITICAL(&lock);
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
