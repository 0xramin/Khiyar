#!/usr/bin/env python3
"""
Fetch open-source dictionaries and Persian font for Khiyar (clean-room).

Sources:
  - Lilak Persian Spellchecking Dictionary (Apache-2.0): https://github.com/b00f/lilak
  - FrequencyWords English & Persian top-50k (CC-BY-SA-4.0 / OpenSubtitles):
    https://github.com/hermitdave/FrequencyWords
  - Vazirmatn Persian Font (SIL OFL 1.1): https://github.com/rastikerdar/vazirmatn
"""

import os
import re
import sys
import urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DICTS_DIR = os.path.join(ROOT, "assets", "dicts")
FONTS_DIR = os.path.join(ROOT, "assets", "fonts")
LICENSES_DIR = os.path.join(ROOT, "assets", "licenses")

HEADERS = {"User-Agent": "khiyar-asset-fetcher/0.1"}


def download(urls, dest_path, label):
    os.makedirs(os.path.dirname(dest_path), exist_ok=True)
    last_err = None
    for url in urls:
        try:
            print(f"[fetch] {label}: {url}")
            req = urllib.request.Request(url, headers=HEADERS)
            with urllib.request.urlopen(req, timeout=30) as resp:
                data = resp.read()
            if len(data) < 256:
                raise RuntimeError(f"unexpectedly small response ({len(data)} bytes)")
            with open(dest_path, "wb") as f:
                f.write(data)
            print(f"[ok]    saved {dest_path} ({len(data):,} bytes)")
            return True
        except Exception as e:
            print(f"[warn]  failed {url}: {e}")
            last_err = e
    print(f"[err]   could not fetch {label}: {last_err}")
    return False


def clean_freq_file(src_path, dst_path, is_persian, max_words=35000):
    words = []
    seen = set()
    fa_re = re.compile(r"^[\u0621-\u064A\u067E\u0686\u0698\u06A9\u06AF\u06CC\u200C]{2,}$")
    en_re = re.compile(r"^[a-z]{2,}$")

    with open(src_path, "r", encoding="utf-8", errors="ignore") as f:
        for line in f:
            parts = line.strip().split()
            if not parts:
                continue
            w = parts[0].strip()
            if not is_persian:
                w = w.lower()
                if not en_re.match(w):
                    continue
            else:
                w = w.replace("\u064a", "\u06cc").replace("\u0643", "\u06a9")
                if not fa_re.match(w):
                    continue
            if w in seen:
                continue
            seen.add(w)
            words.append(w)
            if len(words) >= max_words:
                break

    with open(dst_path, "w", encoding="utf-8", newline="\n") as out:
        for rank, w in enumerate(words, 1):
            out.write(f"{w}\t{rank}\n")
    print(f"[ok]    filtered {len(words):,} words -> {dst_path}")


def main():
    os.makedirs(DICTS_DIR, exist_ok=True)
    os.makedirs(FONTS_DIR, exist_ok=True)
    os.makedirs(LICENSES_DIR, exist_ok=True)

    # 1. Lilak Persian dictionary (Apache-2.0, compiled fa_IR.dic via wooorm/dictionaries & LibreOffice)
    lilak_dest = os.path.join(DICTS_DIR, "fa_lilak.txt")
    download(
        [
            "https://raw.githubusercontent.com/wooorm/dictionaries/main/dictionaries/fa/index.dic",
            "https://raw.githubusercontent.com/LibreOffice/dictionaries/master/fa_IR/fa_IR.dic",
            "https://raw.githubusercontent.com/b00f/lilak/master/dist/fa-IR.dic",
        ],
        lilak_dest,
        "Lilak Persian dictionary",
    )
    download(
        [
            "https://raw.githubusercontent.com/b00f/lilak/master/LICENSE",
            "https://raw.githubusercontent.com/b00f/lilak/main/LICENSE",
        ],
        os.path.join(LICENSES_DIR, "LILAK-LICENSE.txt"),
        "Lilak license",
    )

    # 2. Persian frequency list (FrequencyWords, top 50k)
    fa_raw = os.path.join(DICTS_DIR, "_fa_50k_raw.txt")
    if download(
        [
            "https://raw.githubusercontent.com/hermitdave/FrequencyWords/master/content/2018/fa/fa_50k.txt",
            "https://raw.githubusercontent.com/hermitdave/FrequencyWords/master/content/2016/fa/fa_50k.txt",
        ],
        fa_raw,
        "Persian frequency list (50k)",
    ):
        clean_freq_file(fa_raw, os.path.join(DICTS_DIR, "fa_freq.txt"), is_persian=True)
        os.remove(fa_raw)

    # 3. English frequency list (FrequencyWords, top 50k)
    en_raw = os.path.join(DICTS_DIR, "_en_50k_raw.txt")
    if download(
        [
            "https://raw.githubusercontent.com/hermitdave/FrequencyWords/master/content/2018/en/en_50k.txt",
            "https://raw.githubusercontent.com/hermitdave/FrequencyWords/master/content/2016/en/en_50k.txt",
        ],
        en_raw,
        "English frequency list (50k)",
    ):
        clean_freq_file(en_raw, os.path.join(DICTS_DIR, "en_words.txt"), is_persian=False)
        os.remove(en_raw)

    # 4. Vazirmatn Persian font (SIL OFL 1.1) - Regular & Medium TTF
    download(
        [
            "https://raw.githubusercontent.com/rastikerdar/vazirmatn/master/fonts/ttf/Vazirmatn-Regular.ttf",
            "https://cdn.jsdelivr.net/gh/rastikerdar/vazirmatn@v33.003/fonts/ttf/Vazirmatn-Regular.ttf",
        ],
        os.path.join(FONTS_DIR, "Vazirmatn-Regular.ttf"),
        "Vazirmatn Regular TTF",
    )
    download(
        [
            "https://raw.githubusercontent.com/rastikerdar/vazirmatn/master/fonts/ttf/Vazirmatn-Medium.ttf",
            "https://cdn.jsdelivr.net/gh/rastikerdar/vazirmatn@v33.003/fonts/ttf/Vazirmatn-Medium.ttf",
        ],
        os.path.join(FONTS_DIR, "Vazirmatn-Medium.ttf"),
        "Vazirmatn Medium TTF",
    )
    download(
        [
            "https://raw.githubusercontent.com/rastikerdar/vazirmatn/master/OFL.txt",
        ],
        os.path.join(LICENSES_DIR, "VAZIRMATN-OFL.txt"),
        "Vazirmatn OFL license",
    )

    print("\nDone fetching assets.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
