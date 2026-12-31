#pragma once
typedef int esp_err_t;
#define ESP_OK 0
typedef enum { ESP_OTA_IMG_VALID = 2, ESP_OTA_IMG_PENDING_VERIFY = 1 } esp_ota_img_states_t;
struct esp_partition_t { char label[17]; };
inline const esp_partition_t* esp_ota_get_running_partition() {
  static const esp_partition_t p = {"simulator"};
  return &p;
}
inline esp_err_t esp_ota_get_state_partition(const esp_partition_t*, esp_ota_img_states_t* s) {
  *s = ESP_OTA_IMG_VALID;
  return ESP_OK;
}
inline esp_err_t esp_ota_mark_app_valid_cancel_rollback() { return ESP_OK; }
