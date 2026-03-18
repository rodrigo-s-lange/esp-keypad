#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"

#include "esp_keypad.h"

struct esp_keypad {
    bool used;
    uint8_t rows;
    uint8_t cols;
    uint8_t row_pins[ESP_KEYPAD_MAX_ROWS];
    uint8_t col_pins[ESP_KEYPAD_MAX_COLS];
    char keymap[ESP_KEYPAD_MAX_ROWS * ESP_KEYPAD_MAX_COLS];
    bool stable[ESP_KEYPAD_MAX_ROWS][ESP_KEYPAD_MAX_COLS];
    bool raw[ESP_KEYPAD_MAX_ROWS][ESP_KEYPAD_MAX_COLS];
    uint32_t change_ms[ESP_KEYPAD_MAX_ROWS][ESP_KEYPAD_MAX_COLS];
    uint16_t poll_ms;
    uint16_t debounce_ms;
    char buffer[ESP_KEYPAD_BUFFER_SIZE];
    uint8_t buffer_head;
    uint8_t buffer_tail;
    uint8_t buffer_count;
    char last_key;
    esp_keypad_event_t last_event;
    esp_keypad_event_cb_t callback;
    void *user_ctx;
    uint32_t last_scan_ms;
};

static const char *TAG = "esp_keypad";

static esp_keypad_t s_keypads[ESP_KEYPAD_MAX_INSTANCES];
static SemaphoreHandle_t s_mutex = NULL;
static TaskHandle_t s_task = NULL;
static bool s_initialized = false;
static bool s_log_enabled = false;
static bool s_at_enabled = false;

#define KEYPAD_LOGI(...) do { if (s_log_enabled) ESP_LOGI(TAG, __VA_ARGS__); } while (0)
#define KEYPAD_LOGW(...) do { if (s_log_enabled) ESP_LOGW(TAG, __VA_ARGS__); } while (0)

static uint32_t _now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000ULL);
}

static esp_err_t _check_ready(void)
{
    return s_initialized ? ESP_OK : ESP_ERR_INVALID_STATE;
}

static esp_err_t _validate_pin(uint8_t pin)
{
    if (pin >= GPIO_NUM_MAX) return ESP_ERR_INVALID_ARG;
    if (((SOC_GPIO_VALID_GPIO_MASK >> pin) & 0x1ULL) == 0ULL) return ESP_ERR_INVALID_ARG;
    return ESP_OK;
}

static esp_err_t _configure_row_pin(uint8_t pin)
{
    gpio_config_t cfg = {
        .pin_bit_mask = 1ULL << pin,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    esp_err_t err = gpio_config(&cfg);
    if (err != ESP_OK) return err;
    return gpio_set_level((gpio_num_t)pin, 1);
}

static esp_err_t _configure_col_pin(uint8_t pin)
{
    gpio_config_t cfg = {
        .pin_bit_mask = 1ULL << pin,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    return gpio_config(&cfg);
}

static char _key_at(const esp_keypad_t *keypad, uint8_t row, uint8_t col)
{
    return keypad->keymap[(row * keypad->cols) + col];
}

static void _push_key_locked(esp_keypad_t *keypad, char key)
{
    if (key == '\0') return;

    keypad->buffer[keypad->buffer_head] = key;
    keypad->buffer_head = (uint8_t)((keypad->buffer_head + 1U) % ESP_KEYPAD_BUFFER_SIZE);
    if (keypad->buffer_count == ESP_KEYPAD_BUFFER_SIZE) {
        keypad->buffer_tail = (uint8_t)((keypad->buffer_tail + 1U) % ESP_KEYPAD_BUFFER_SIZE);
    } else {
        keypad->buffer_count++;
    }
}

static void _emit_event_locked(esp_keypad_t *keypad, uint8_t row, uint8_t col, esp_keypad_event_t event)
{
    esp_keypad_event_cb_t callback = keypad->callback;
    void *user_ctx = keypad->user_ctx;
    char key = _key_at(keypad, row, col);

    keypad->last_key = key;
    keypad->last_event = event;
    if (event == ESP_KEYPAD_EVENT_PRESS) {
        _push_key_locked(keypad, key);
    }

    if (callback == NULL) return;

    xSemaphoreGive(s_mutex);
    callback(keypad, row, col, key, event, user_ctx);
    (void)xSemaphoreTake(s_mutex, portMAX_DELAY);
}

static void _scan_keypad_locked(esp_keypad_t *keypad, uint32_t now_ms)
{
    for (uint8_t row = 0; row < keypad->rows; row++) {
        for (uint8_t i = 0; i < keypad->rows; i++) {
            gpio_set_level((gpio_num_t)keypad->row_pins[i], (i == row) ? 0 : 1);
        }

        esp_rom_delay_us(3);

        for (uint8_t col = 0; col < keypad->cols; col++) {
            bool pressed = (gpio_get_level((gpio_num_t)keypad->col_pins[col]) == 0);
            if (pressed != keypad->raw[row][col]) {
                keypad->raw[row][col] = pressed;
                keypad->change_ms[row][col] = now_ms;
            }

            if ((now_ms - keypad->change_ms[row][col]) < keypad->debounce_ms) {
                continue;
            }

            if (keypad->stable[row][col] != keypad->raw[row][col]) {
                keypad->stable[row][col] = keypad->raw[row][col];
                _emit_event_locked(keypad,
                                   row,
                                   col,
                                   keypad->stable[row][col] ? ESP_KEYPAD_EVENT_PRESS : ESP_KEYPAD_EVENT_RELEASE);
            }
        }
    }

    for (uint8_t row = 0; row < keypad->rows; row++) {
        gpio_set_level((gpio_num_t)keypad->row_pins[row], 1);
    }
}

static void _task(void *arg)
{
    (void)arg;

    while (1) {
        if (!s_initialized) {
            break;
        }

        if (xSemaphoreTake(s_mutex, portMAX_DELAY) == pdTRUE) {
            uint32_t now_ms = _now_ms();
            uint32_t next_delay_ms = ESP_KEYPAD_DEFAULT_POLL_MS;
            for (size_t i = 0; i < ESP_KEYPAD_MAX_INSTANCES; i++) {
                if (s_keypads[i].used) {
                    uint16_t poll_ms = (s_keypads[i].poll_ms != 0U) ? s_keypads[i].poll_ms : ESP_KEYPAD_DEFAULT_POLL_MS;
                    uint32_t elapsed = now_ms - s_keypads[i].last_scan_ms;
                    if (s_keypads[i].last_scan_ms == 0U || elapsed >= poll_ms) {
                        s_keypads[i].last_scan_ms = now_ms;
                        _scan_keypad_locked(&s_keypads[i], now_ms);
                        elapsed = 0U;
                    }

                    uint32_t remaining = (elapsed >= poll_ms) ? 1U : (uint32_t)(poll_ms - elapsed);
                    if (remaining < next_delay_ms) {
                        next_delay_ms = remaining;
                    }
                }
            }
            xSemaphoreGive(s_mutex);
            vTaskDelay(pdMS_TO_TICKS(next_delay_ms));
            continue;
        }
        vTaskDelay(pdMS_TO_TICKS(ESP_KEYPAD_DEFAULT_POLL_MS));
    }

    if (s_task == xTaskGetCurrentTaskHandle()) {
        s_task = NULL;
    }
    vTaskDelete(NULL);
}

const char *esp_keypad_event_to_string(esp_keypad_event_t event)
{
    switch (event) {
        case ESP_KEYPAD_EVENT_PRESS: return "PRESS";
        case ESP_KEYPAD_EVENT_RELEASE: return "RELEASE";
        default: return "NONE";
    }
}

esp_err_t esp_keypad_init(bool log_enabled, bool at_enabled)
{
    if (s_initialized) return ESP_ERR_INVALID_STATE;

    s_log_enabled = log_enabled;
    s_at_enabled = at_enabled;

    s_mutex = xSemaphoreCreateMutex();
    if (s_mutex == NULL) {
        s_log_enabled = false;
        s_at_enabled = false;
        return ESP_ERR_NO_MEM;
    }

    memset(s_keypads, 0, sizeof(s_keypads));
    s_initialized = true;

    BaseType_t ok = xTaskCreate(_task, "esp_keypad", 3072, NULL, 7, &s_task);
    if (ok != pdPASS) {
        s_initialized = false;
        vSemaphoreDelete(s_mutex);
        s_mutex = NULL;
        s_log_enabled = false;
        s_at_enabled = false;
        return ESP_ERR_NO_MEM;
    }

    if (s_at_enabled) {
        KEYPAD_LOGW("AT integration requested but not implemented yet");
    }
    KEYPAD_LOGI("initialized (AT=%s)", s_at_enabled ? "reserved" : "off");
    return ESP_OK;
}

esp_err_t esp_keypad_deinit(void)
{
    if (!s_initialized) return ESP_ERR_INVALID_STATE;

    s_initialized = false;
    if (s_task != NULL) {
        TaskHandle_t task = s_task;
        for (int i = 0; i < 20 && s_task == task; i++) {
            vTaskDelay(pdMS_TO_TICKS(1));
        }
        if (s_task == task) {
            s_task = NULL;
            vTaskDelete(task);
        }
    }
    if (s_mutex != NULL) {
        vSemaphoreDelete(s_mutex);
        s_mutex = NULL;
    }
    memset(s_keypads, 0, sizeof(s_keypads));
    KEYPAD_LOGI("deinitialized");
    s_log_enabled = false;
    s_at_enabled = false;
    return ESP_OK;
}

bool esp_keypad_is_initialized(void)
{
    return s_initialized;
}

esp_err_t esp_keypad_create(const esp_keypad_config_t *config, esp_keypad_t **out_keypad)
{
    if (config == NULL || out_keypad == NULL) return ESP_ERR_INVALID_ARG;
    if (config->rows == 0 || config->cols == 0) return ESP_ERR_INVALID_ARG;
    if (config->rows > ESP_KEYPAD_MAX_ROWS || config->cols > ESP_KEYPAD_MAX_COLS) return ESP_ERR_INVALID_ARG;
    if (config->row_pins == NULL || config->col_pins == NULL || config->keymap == NULL) return ESP_ERR_INVALID_ARG;

    esp_err_t err = _check_ready();
    if (err != ESP_OK) return err;

    for (uint8_t i = 0; i < config->rows; i++) {
        err = _validate_pin(config->row_pins[i]);
        if (err != ESP_OK) return err;
        err = _configure_row_pin(config->row_pins[i]);
        if (err != ESP_OK) return err;
    }

    for (uint8_t i = 0; i < config->cols; i++) {
        err = _validate_pin(config->col_pins[i]);
        if (err != ESP_OK) return err;
        err = _configure_col_pin(config->col_pins[i]);
        if (err != ESP_OK) return err;
    }

    if (xSemaphoreTake(s_mutex, portMAX_DELAY) != pdTRUE) return ESP_ERR_TIMEOUT;
    for (size_t i = 0; i < ESP_KEYPAD_MAX_INSTANCES; i++) {
        if (s_keypads[i].used) continue;

        esp_keypad_t *keypad = &s_keypads[i];
        memset(keypad, 0, sizeof(*keypad));
        keypad->used = true;
        keypad->rows = config->rows;
        keypad->cols = config->cols;
        keypad->poll_ms = (config->poll_ms != 0U) ? config->poll_ms : ESP_KEYPAD_DEFAULT_POLL_MS;
        keypad->debounce_ms = (config->debounce_ms != 0U) ? config->debounce_ms : ESP_KEYPAD_DEFAULT_DEBOUNCE_MS;
        keypad->callback = config->callback;
        keypad->user_ctx = config->user_ctx;
        keypad->last_scan_ms = 0U;
        memcpy(keypad->row_pins, config->row_pins, config->rows);
        memcpy(keypad->col_pins, config->col_pins, config->cols);
        memcpy(keypad->keymap, config->keymap, (size_t)(config->rows * config->cols));
        keypad->last_event = ESP_KEYPAD_EVENT_NONE;
        *out_keypad = keypad;
        KEYPAD_LOGI("created rows=%u cols=%u poll=%u debounce=%u",
                    (unsigned)keypad->rows,
                    (unsigned)keypad->cols,
                    (unsigned)keypad->poll_ms,
                    (unsigned)keypad->debounce_ms);
        xSemaphoreGive(s_mutex);
        return ESP_OK;
    }
    xSemaphoreGive(s_mutex);
    return ESP_ERR_NO_MEM;
}

esp_err_t esp_keypad_delete(esp_keypad_t *keypad)
{
    esp_err_t err = _check_ready();
    if (err != ESP_OK) return err;
    if (keypad == NULL) return ESP_ERR_INVALID_ARG;

    if (xSemaphoreTake(s_mutex, portMAX_DELAY) != pdTRUE) return ESP_ERR_TIMEOUT;
    KEYPAD_LOGI("deleted keypad rows=%u cols=%u", (unsigned)keypad->rows, (unsigned)keypad->cols);
    memset(keypad, 0, sizeof(*keypad));
    xSemaphoreGive(s_mutex);
    return ESP_OK;
}

esp_err_t esp_keypad_set_callback(esp_keypad_t *keypad, esp_keypad_event_cb_t callback, void *user_ctx)
{
    if (keypad == NULL) return ESP_ERR_INVALID_ARG;
    if (xSemaphoreTake(s_mutex, portMAX_DELAY) != pdTRUE) return ESP_ERR_TIMEOUT;
    keypad->callback = callback;
    keypad->user_ctx = user_ctx;
    KEYPAD_LOGI("set callback rows=%u cols=%u", (unsigned)keypad->rows, (unsigned)keypad->cols);
    xSemaphoreGive(s_mutex);
    return ESP_OK;
}

esp_err_t esp_keypad_process(esp_keypad_t *keypad)
{
    esp_err_t err = _check_ready();
    if (err != ESP_OK) return err;
    if (keypad == NULL) return ESP_ERR_INVALID_ARG;

    if (xSemaphoreTake(s_mutex, portMAX_DELAY) != pdTRUE) return ESP_ERR_TIMEOUT;
    _scan_keypad_locked(keypad, _now_ms());
    xSemaphoreGive(s_mutex);
    return ESP_OK;
}

esp_err_t esp_keypad_process_all(void)
{
    esp_err_t err = _check_ready();
    if (err != ESP_OK) return err;

    if (xSemaphoreTake(s_mutex, portMAX_DELAY) != pdTRUE) return ESP_ERR_TIMEOUT;
    uint32_t now_ms = _now_ms();
    for (size_t i = 0; i < ESP_KEYPAD_MAX_INSTANCES; i++) {
        if (s_keypads[i].used) {
            _scan_keypad_locked(&s_keypads[i], now_ms);
        }
    }
    xSemaphoreGive(s_mutex);
    return ESP_OK;
}

size_t esp_keypad_available(const esp_keypad_t *keypad)
{
    return (keypad != NULL) ? keypad->buffer_count : 0U;
}

esp_err_t esp_keypad_pop_key(esp_keypad_t *keypad, char *out_key)
{
    esp_err_t err = _check_ready();
    if (err != ESP_OK) return err;
    if (keypad == NULL || out_key == NULL) return ESP_ERR_INVALID_ARG;

    if (xSemaphoreTake(s_mutex, portMAX_DELAY) != pdTRUE) return ESP_ERR_TIMEOUT;
    if (keypad->buffer_count == 0U) {
        xSemaphoreGive(s_mutex);
        return ESP_ERR_NOT_FOUND;
    }

    *out_key = keypad->buffer[keypad->buffer_tail];
    keypad->buffer_tail = (uint8_t)((keypad->buffer_tail + 1U) % ESP_KEYPAD_BUFFER_SIZE);
    keypad->buffer_count--;
    xSemaphoreGive(s_mutex);
    return ESP_OK;
}

esp_err_t esp_keypad_get_sequence(const esp_keypad_t *keypad, char *out, size_t len)
{
    esp_err_t err = _check_ready();
    if (err != ESP_OK) return err;
    if (keypad == NULL || out == NULL || len == 0U) return ESP_ERR_INVALID_ARG;

    if (xSemaphoreTake(s_mutex, portMAX_DELAY) != pdTRUE) return ESP_ERR_TIMEOUT;

    size_t count = keypad->buffer_count;
    size_t copy_len = (count < (len - 1U)) ? count : (len - 1U);
    for (size_t i = 0; i < copy_len; i++) {
        size_t idx = (keypad->buffer_tail + i) % ESP_KEYPAD_BUFFER_SIZE;
        out[i] = keypad->buffer[idx];
    }
    out[copy_len] = '\0';
    xSemaphoreGive(s_mutex);
    return ESP_OK;
}

esp_err_t esp_keypad_clear_sequence(esp_keypad_t *keypad)
{
    esp_err_t err = _check_ready();
    if (err != ESP_OK) return err;
    if (keypad == NULL) return ESP_ERR_INVALID_ARG;

    if (xSemaphoreTake(s_mutex, portMAX_DELAY) != pdTRUE) return ESP_ERR_TIMEOUT;
    keypad->buffer_head = 0U;
    keypad->buffer_tail = 0U;
    keypad->buffer_count = 0U;
    memset(keypad->buffer, 0, sizeof(keypad->buffer));
    xSemaphoreGive(s_mutex);
    return ESP_OK;
}

bool esp_keypad_is_pressed(const esp_keypad_t *keypad, uint8_t row, uint8_t col)
{
    if (keypad == NULL || row >= keypad->rows || col >= keypad->cols) return false;
    return keypad->stable[row][col];
}

char esp_keypad_get_key(const esp_keypad_t *keypad, uint8_t row, uint8_t col)
{
    if (keypad == NULL || row >= keypad->rows || col >= keypad->cols) return '\0';
    return _key_at(keypad, row, col);
}

char esp_keypad_get_last_key(const esp_keypad_t *keypad)
{
    return (keypad != NULL) ? keypad->last_key : '\0';
}

esp_keypad_event_t esp_keypad_get_last_event(const esp_keypad_t *keypad)
{
    return (keypad != NULL) ? keypad->last_event : ESP_KEYPAD_EVENT_NONE;
}
