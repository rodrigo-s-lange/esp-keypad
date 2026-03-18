# esp_keypad examples

## 3x3 matrix

```c
static const uint8_t ROWS[] = {18, 19, 21};
static const uint8_t COLS[] = {22, 23, 25};
static const char KEYMAP[3][3] = {
    {'1', '2', '3'},
    {'4', '5', '6'},
    {'7', '8', '9'},
};
```

```c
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
        // pressed key
    }
}
```

```c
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
```

## Query last key

```c
char last = esp_keypad_get_last_key(keypad);
esp_keypad_event_t event = esp_keypad_get_last_event(keypad);
```

## Read typed sequence

```c
char seq[ESP_KEYPAD_BUFFER_SIZE + 1];
ESP_ERROR_CHECK(esp_keypad_get_sequence(keypad, seq, sizeof(seq)));
```

## Pop one key at a time

```c
char key = '\0';
while (esp_keypad_pop_key(keypad, &key) == ESP_OK) {
    // consume key
}
```

## Clear sequence buffer

```c
ESP_ERROR_CHECK(esp_keypad_clear_sequence(keypad));
```
