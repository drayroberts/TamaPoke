#pragma once
#include "esp_crt_bundle.h"
struct FakeHttp { std::string body; size_t at = 0; bool found = false; };
typedef FakeHttp *esp_http_client_handle_t;
typedef struct { const char *url; const char *user_agent; int timeout_ms; int buffer_size; int buffer_size_tx; esp_err_t (*crt_bundle_attach)(void *); } esp_http_client_config_t;
esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t *);
esp_err_t esp_http_client_open(esp_http_client_handle_t, int);
int64_t esp_http_client_fetch_headers(esp_http_client_handle_t);
int esp_http_client_get_status_code(esp_http_client_handle_t);
int esp_http_client_read(esp_http_client_handle_t, char *, int);
esp_err_t esp_http_client_close(esp_http_client_handle_t);
esp_err_t esp_http_client_cleanup(esp_http_client_handle_t);
