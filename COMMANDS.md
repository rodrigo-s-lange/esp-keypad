# esp_keypad commands

The current version does not register AT commands yet.

## Current scope

- GPIO matrix scan
- row-major key mapping
- debounce
- sequence buffer
- callback-based press/release events

## Validation

```bash
cmd /c "call C:\esp\release-v6.0\esp-idf\export.bat && idf.py build"
```
