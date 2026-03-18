# esp_keypad

Lightweight matrix keypad driver for ESP-IDF.

## Features

- small matrix keypads like `3x3`, `3x4`, `4x4`
- non-blocking scan task
- debounce
- per-key `PRESS` / `RELEASE`
- simple row-major keymap
- circular buffer for typed key sequence
- optional internal logs

## Init policy

`esp_keypad_init(log_enabled, at_enabled)` controls optional behavior.

- `log_enabled`
  - enables component logs
- `at_enabled`
  - reserved for future AT integration
  - currently accepted but ignored by the implementation

## Design

- fixed slots: `ESP_KEYPAD_MAX_INSTANCES`
- no `malloc`
- one internal polling task
- direct GPIO scan using rows as outputs and columns as inputs with pull-up
- each keypad instance respects its own `poll_ms`

Current implementation assumes the common keypad wiring model:

- active row driven low during scan
- columns read low when pressed
- column pull-up enabled internally

## Basic example

```c
#include "esp_keypad.h"

static const uint8_t ROWS[] = {18, 19, 21};
static const uint8_t COLS[] = {22, 23, 25};
static const char KEYMAP[3][3] = {
    {'1', '2', '3'},
    {'4', '5', '6'},
    {'7', '8', '9'},
};

static void on_key(esp_keypad_t *keypad,
                   uint8_t row,
                   uint8_t col,
                   char key,
                   esp_keypad_event_t event,
                   void *ctx)
{
    (void)keypad;
    (void)ctx;
    if (event == ESP_KEYPAD_EVENT_PRESS) {
        // use key
    }
}

void app_main(void)
{
    esp_keypad_t *keypad = NULL;
    esp_keypad_config_t cfg = {
        .rows = 3,
        .cols = 3,
        .row_pins = ROWS,
        .col_pins = COLS,
        .keymap = &KEYMAP[0][0],
        .callback = on_key,
    };

    ESP_ERROR_CHECK(esp_keypad_init(false, false));
    ESP_ERROR_CHECK(esp_keypad_create(&cfg, &keypad));
}
```

## API

- `esp_keypad_init(log_enabled, at_enabled)`
- `esp_keypad_deinit()`
- `esp_keypad_is_initialized()`
- `esp_keypad_create()`
- `esp_keypad_delete()`
- `esp_keypad_set_callback()`
- `esp_keypad_process()`
- `esp_keypad_process_all()`
- `esp_keypad_available()`
- `esp_keypad_pop_key()`
- `esp_keypad_get_sequence()`
- `esp_keypad_clear_sequence()`
- `esp_keypad_is_pressed()`
- `esp_keypad_get_key()`
- `esp_keypad_get_last_key()`
- `esp_keypad_get_last_event()`
- `esp_keypad_event_to_string()`

## Notes

- Public API is non-blocking.
- This version does not implement ghost-key filtering.
- This version does not register AT commands yet.
- If keypad ownership needs to be integrated with `esp_gpio`, that should be added explicitly in a later revision.

## Repository

https://github.com/rodrigo-s-lange/esp-keypad
