#include <esp_partition.h>
#include <nvs.h>
#include <cstring>

// The pinned SDK's ble_store_nvs.c uses nvs_open("nimble_bond", ...).
// Keep its key format and persistence code, but isolate this firmware's bonds.
extern "C" esp_err_t __real_nvs_open(const char*, nvs_open_mode_t, nvs_handle_t*);
extern "C" esp_err_t __wrap_nvs_open(const char* name, nvs_open_mode_t mode, nvs_handle_t* out) {
  return __real_nvs_open(name && std::strcmp(name,"nimble_bond") == 0 ? "presenter-bond" : name,mode,out);
}

// Arduino 3.3.7 attempts to format the default NVS on startup when its
// layout is incompatible or full. Preserve existing firmware's data in that
// case. Individual NVS page erases during normal commits remain available.
extern "C" esp_err_t __real_esp_partition_erase_range(const esp_partition_t*, size_t, size_t);
extern "C" esp_err_t __wrap_esp_partition_erase_range(const esp_partition_t* p, size_t at, size_t bytes) {
  if (p && p->type == ESP_PARTITION_TYPE_DATA && p->subtype == ESP_PARTITION_SUBTYPE_DATA_NVS &&
      at == 0 && bytes == p->size) return ESP_ERR_NOT_SUPPORTED;
  return __real_esp_partition_erase_range(p,at,bytes);
}
