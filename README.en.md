<img src="docs/images/aquaduo.png" width="96" alt="">

# AquaDuo

[中文](README.md) | **English**

AquaDuo is a Zhuyin (Bopomofo) input method for Windows 10 and 11. Even if you press the wrong keys, AquaDuo determines what you meant to type and suggests the right words. Everything runs on your PC, offline.

AquaDuo is based on [AquaType](https://github.com/dio7153/AquaType), the Zhuyin input method for Mac by Dio Hsieh. **It is not an official AquaType release. For the Mac version, go to [dio7153/AquaType](https://github.com/dio7153/AquaType).**

![Windows 10/11](https://img.shields.io/badge/Windows-10%20%2F%2011%20x64-0078D4)
[![License](https://img.shields.io/badge/license-GPL--3.0%20%2F%20Apache--2.0%20%2F%20CC%20BY--NC%204.0-blue)](windows/install/legal/NOTICE.txt)

<img src="docs/images/demo.gif" width="560" alt="Even with many wrong keys, the right sentence is suggested">

(The recording shows AquaType on a Mac; AquaDuo uses the same model.)

## Download and use

- **Download:** [Releases](https://github.com/andy86865486/AquaDuo/releases): get the newest `AquaDuo-<version>-Setup.exe`. It is a public beta for now.
- **Installing, settings, uninstalling and known limitations:** [windows/README.md](windows/README.md) (in Traditional Chinese).
- **System requirements:** 64-bit (x64) Windows 10 or 11. A CPU with AVX2 works best; an older PC can use a discrete graphics card instead.

## Features

- **Typo tolerance:** when you press a neighboring key, miss a key, press an extra key, or swap two keys, AquaDuo works out the words you meant to type.
- **Whole-sentence input:** type a full sentence in Zhuyin to get the complete sentence, or press Tab to choose words one segment at a time.
- **What you typed comes early:** after the model's two likeliest suggestions come the common words that sound exactly as typed, spoken ones such as 對欸 and 好耶 included.
- **Personal memory:** the words you choose are suggested first next time.
- **CPU or graphics card:** setup measures which is faster on your PC. AquaDuo is idle when you aren't typing, and lowers its load while a full-screen game is in front.
- **Microsoft Bopomofo's habits if you want them:** punctuation, left and right Shift, Chinese/English mode and paging with Space can all be changed.
- **English completion:** suggests English words as you type (off by default).

## Origin and acknowledgments

- **[AquaType](https://github.com/dio7153/AquaType)** by Dio Hsieh. AquaDuo's model, dictionaries and way of decoding come from it. This repository is a fork of it and keeps the Mac version's source.
- **AquaType's Windows version** - the text service, settings window, C++ engine and CPU decoder - was first written by [irisgameparadise](https://github.com/irisgameparadise) and [merged into AquaType](https://github.com/dio7153/AquaType/pull/3) in October 2026. AquaDuo continues from there, and has taken over later security fixes from the same author's [Huiyi (會意注音)](https://github.com/irisgameparadise/huiyi).
- **[Squirrel](https://github.com/rime/squirrel)** and [RIME](https://rime.im), by Lotem (佛振) and contributors.
- For the sources of the dictionaries, readings, English word list and libraries, see [windows/install/legal/NOTICE.txt](windows/install/legal/NOTICE.txt).
- [Claude Code](https://github.com/anthropics/claude-code) (Anthropic), for help writing code and documentation.

None of these authors endorses AquaDuo. Please report AquaDuo's problems in [its own Issues](https://github.com/andy86865486/AquaDuo/issues), not to them.

## License

- Text service and settings window: GNU General Public License v3.0 (GPL-3.0).
- Engine and decoder: Apache License 2.0.
- Model: Creative Commons Attribution-NonCommercial 4.0 International (CC BY-NC 4.0), **for non-commercial use only**. For the model and its training data, see [MODEL.en.md](MODEL.en.md); in research, please cite [AquaType](https://doi.org/10.5281/zenodo.23289528).
- Dictionary data: each source's own license.

The Windows version's full texts are in [windows/install/legal](windows/install/legal); [NOTICE.txt](NOTICE.txt) in the root is the Mac version's.
