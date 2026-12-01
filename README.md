# vtype

Zero-CRT, low-latency Vietnamese IME for Windows.

## Keys
- `Ctrl + Shift`: Toggle VI / EN (Red = VI, Blue = EN)
- `F11`: Switch Telex / VNI
- `Right-click tray icon`: Exit

## Auto-start
Press `Win + R`, run `shell:startup`, and drop `vtype.exe` inside.

## Build
```bat
gcc -O3 -march=native -flto -s -mwindows -nostdlib -fno-ident -fno-unwind-tables -fno-asynchronous-unwind-tables -Wl,-e,entry src\main.c src\ime.c src\tray.c -o vtype.exe -lkernel32 -luser32 -lshell32
```

## Test
Requires Python 3 and GCC (or set `CC` to a compatible C compiler). The runner feeds
the Telex keystrokes in `tests/input.txt` through the IME and compares the result
with `tests/expected.txt`; blank lines and trailing spaces in the input are ignored.
Edit those files to add or change a typing case.

```sh
python3 tests/run_tests.py
```