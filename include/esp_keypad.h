#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define ESP_KEYPAD_MAX_INSTANCES         4U
#define ESP_KEYPAD_MAX_ROWS              8U
#define ESP_KEYPAD_MAX_COLS              8U
#define ESP_KEYPAD_BUFFER_SIZE           32U
#define ESP_KEYPAD_DEFAULT_POLL_MS       10U
#define ESP_KEYPAD_DEFAULT_DEBOUNCE_MS   30U

typedef struct esp_keypad esp_keypad_t;

typedef enum {
    ESP_KEYPAD_EVENT_NONE = 0,
    ESP_KEYPAD_EVENT_PRESS,
    ESP_KEYPAD_EVENT_RELEASE,
} esp_keypad_event_t;

typedef void (*esp_keypad_event_cb_t)(esp_keypad_t *keypad,
                                      uint8_t row,
                                      uint8_t col,
                                      char key,
                                      esp_keypad_event_t event,
                                      void *user_ctx);

typedef struct {
    uint8_t rows;
    uint8_t cols;
    const uint8_t *row_pins;
    const uint8_t *col_pins;
    const char *keymap;
    uint16_t poll_ms;
    uint16_t debounce_ms;
    esp_keypad_event_cb_t callback;
    void *user_ctx;
} esp_keypad_config_t;

/**
 * @brief Initialize esp_keypad component.
 *
 * @param log_enabled Enable internal component logs.
 * @param at_enabled  Reserved for future AT integration. Currently ignored.
 */
esp_err_t esp_keypad_init(bool log_enabled, bool at_enabled);
esp_err_t esp_keypad_deinit(void);
bool esp_keypad_is_initialized(void);

esp_err_t esp_keypad_create(const esp_keypad_config_t *config, esp_keypad_t **out_keypad);
esp_err_t esp_keypad_delete(esp_keypad_t *keypad);

esp_err_t esp_keypad_set_callback(esp_keypad_t *keypad, esp_keypad_event_cb_t callback, void *user_ctx);
esp_err_t esp_keypad_process(esp_keypad_t *keypad);
esp_err_t esp_keypad_process_all(void);

size_t esp_keypad_available(const esp_keypad_t *keypad);
esp_err_t esp_keypad_pop_key(esp_keypad_t *keypad, char *out_key);
esp_err_t esp_keypad_get_sequence(const esp_keypad_t *keypad, char *out, size_t len);
esp_err_t esp_keypad_clear_sequence(esp_keypad_t *keypad);

bool esp_keypad_is_pressed(const esp_keypad_t *keypad, uint8_t row, uint8_t col);
char esp_keypad_get_key(const esp_keypad_t *keypad, uint8_t row, uint8_t col);
char esp_keypad_get_last_key(const esp_keypad_t *keypad);
esp_keypad_event_t esp_keypad_get_last_event(const esp_keypad_t *keypad);
const char *esp_keypad_event_to_string(esp_keypad_event_t event);

#ifdef __cplusplus
}
#endif
