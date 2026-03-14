# esp_keypad

Lightweight matrix keypad driver for ESP-IDF.

This component is focused on:

- small matrix keypads like `3x3`, `3x4`, `4x4`
- non-blocking scan task
- debounce
- per-key `PRESS` / `RELEASE`
- simple keymap using a row-major table
- circular buffer for typed key sequence

## Design

- fixed slots: `ESP_KEYPAD_MAX_INSTANCES`
- no `malloc`
- one internal polling task
- direct GPIO scan using rows as outputs and columns as inputs with pull-up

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

    ESP_ERROR_CHECK(esp_keypad_init());
    ESP_ERROR_CHECK(esp_keypad_create(&cfg, &keypad));
}
```

## Keymap model

Use a row-major layout:

```c
static const char KEYMAP[3][3] = {
    {'1', '2', '3'},
    {'4', '5', '6'},
    {'7', '8', '9'},
};
```

and pass:

```c
.keymap = &KEYMAP[0][0]
```

This keeps the application-side syntax simple while the driver stores it internally as a flat table.

## API

- `esp_keypad_init()`
- `esp_keypad_deinit()`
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

## Sequence buffer

Each keypad stores typed keys in an internal circular buffer.

Rules:

- only `PRESS` events are stored
- `RELEASE` events are not stored
- when the buffer fills, the oldest key is overwritten

Useful for:

- PIN/password entry
- local command sequences
- debug of recent keypad activity

Example:

```c
char seq[ESP_KEYPAD_BUFFER_SIZE + 1];

ESP_ERROR_CHECK(esp_keypad_get_sequence(keypad, seq, sizeof(seq)));
// seq now contains recent pressed keys in order

ESP_ERROR_CHECK(esp_keypad_clear_sequence(keypad));
```

## Notes

- This first version does not implement ghost-key filtering.
- This first version does not expose AT commands yet.
- If you need keypad ownership integrated with `esp_gpio`, add it in the next step instead of overloading the initial API now.

## Repository

https://github.com/rodrigo-s-lange/esp-keypad
