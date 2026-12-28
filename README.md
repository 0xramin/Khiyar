# Khiyar (خیار)

Cross-platform smart Persian/English typing assistant written in **C99**, with a native bilingual (Persian RTL / English LTR) desktop UI powered by [**0xramin/CUI**](https://github.com/0xramin/CUI) (`CUI_TEXT_SHAPING=ON`).

## Features
- **Pure C99 Core (`src/core/`):** Zero OS dependencies. Physical-key dual layout mapping (`ISIRI 9147`, `Windows Legacy`, `macOS Persian`), FNV-1a Hash Table dictionary (121K+ Persian + 35K+ English words + morphological forms), contextual bilingual ambiguity resolution, technical-term protection, automatic Persian **ZWNJ** (`می‌روم`, `کتاب‌ها`), BiDi isolation, Persian digits & amount formatting, quick Backspace Undo, and Ctrl+Z exception learning.
- **Cross-Platform Backends (`src/platform/`):**
  - **Windows:** `WH_KEYBOARD_LL` + `WH_MOUSE_LL` + `SendInput(KEYEVENTF_UNICODE)` + COM UIAutomation privacy guards (Password / Payment / Non-Text) + single-instance guard + CUI-styled System Tray popover
  - **Linux:** Native **IBus Engine** (`libibus-1.0`, Wayland + X11, default) + opt-in **experimental** pure-C `evdev`/`uinput` backend (`-DKHIYAR_LINUX_BACKEND=evdev`; non-grabbing, relies on `Ctrl+Shift+U` for Unicode input) + `StatusNotifierItem` tray + single-instance lock
  - **macOS:** `CGEventTapCreate` + Carbon `TIS` layout switching + `AXUIElement` / `SecureEventInput` privacy guards + `NSStatusBar` CUI popover + single-instance lock
- **Native CUI Interface (`src/ui/`):** Collapsible NavigationView sidebar & icon rail, custom CUI-styled floating System Tray menu, live RTL/LTR switching, Light/Dark/System theme, Vazirmatn primary Persian font, Live Engine Sandbox, interactive hotkey recorder, Browser Font Manager, and opt-in GitHub Releases updater (100% offline by default).

## Build

```sh
# 1. Clone 0xramin/CUI (tested with commit 9c5ae12) into third_party/CUI
git clone https://github.com/0xramin/CUI.git third_party/CUI
git -C third_party/CUI checkout 9c5ae12

# 2. (Optional) Re-fetch open-source dictionaries & Vazirmatn font
python3 tools/fetch_assets.py

# 3. Configure & build
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j

# 4. Run C99 core tests (including Virtual Editor & buffer-safety tests)
ctest --test-dir build --output-on-failure

# 5. (Linux IBus) Install binary, assets, and IBus component descriptor
sudo cmake --install build
ibus restart

# 6. Run CLI or GUI
./build/khiyar_cli "sghl o,fd? odhv"
./build/Khiyar      # Windows: build/Khiyar.exe
```

## Third-Party Assets & Licenses
- **Lilak Persian Dictionary** (`assets/dicts/fa_lilak.txt`): Apache-2.0 — see `assets/licenses/LILAK-LICENSE.txt`
- **FrequencyWords** (`assets/dicts/fa_freq.txt`, `assets/dicts/en_words.txt`): CC-BY-SA-4.0 (OpenSubtitles / HermitDave) — see `assets/licenses/FREQUENCY-WORDS-CC-BY-SA-4.0.txt`
- **Vazirmatn Font** (`assets/fonts/Vazirmatn-*.ttf`): SIL OFL 1.1 — see `assets/licenses/VAZIRMATN-OFL.txt`

### Linux dependencies (Debian/Ubuntu)
```sh
sudo apt install build-essential cmake ninja-build pkg-config \
  libx11-dev libxrandr-dev libxcursor-dev libxi-dev libgl-dev \
  libibus-1.0-dev libglib2.0-dev
```

### macOS
```sh
xcode-select --install
brew install cmake
git clone https://github.com/0xramin/CUI.git third_party/CUI
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```
