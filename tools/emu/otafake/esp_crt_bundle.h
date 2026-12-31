#pragma once
#include "fake.h"
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_FAIL -1
esp_err_t esp_crt_bundle_attach(void *conf);
