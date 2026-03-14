# esp_keypad commands

## Build

```bash
cmd /c "call C:\esp\release-v6.0\esp-idf\export.bat && idf.py build"
```

## Flash and monitor

```bash
cmd /c "call C:\esp\release-v6.0\esp-idf\export.bat && idf.py -p COM6 flash monitor"
```

## Notes

- No AT commands yet in this first version.
- Focus is GPIO matrix scan + key mapping + sequence buffer.
