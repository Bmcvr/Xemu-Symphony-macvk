# Xemu Symphony

[![License: GPL v2](https://img.shields.io/badge/License-GPL%20v2-blue.svg)](#license--attribution)
[![Release: Release 5](https://img.shields.io/badge/Release-release5-brightgreen.svg)](#roadmap--release-history)
[![Audio: Dolby Atmos | 5.1 LPCM | 3D Binaural](https://img.shields.io/badge/Audio-Dolby%20Atmos%20%7C%205.1%20LPCM%20%7C%203D%20Binaural-orange.svg)](#quick-start-using-xemu-symphony)
[![Canonical Home: Emusyne](https://img.shields.io/badge/Play%20Now%20on-Emusyne-blueviolet.svg)](https://github.com/raddad772/emusyne)

> ### Looking to Play Original Xbox Games? Go Get **Emusyne**!
> **The Symphony audio engine now has an official, permanent home inside [Emusyne](https://github.com/raddad772/emusyne).**
>
> Everything pioneered in Xemu Symphony from true discrete 5.1 surround, 3D binaural headphone audio, automatic live HLE reverb, and native Windows Spatial Audio (Dolby Atmos / DTS:X) is built directly into Emusyne from day one, paired with [`@raddad772`'s](https://github.com/raddad772) own silicon-accurate APU/DSP research and modern emulator architecture.
>
> **Xemu Symphony is not recommended as a daily-driver emulator for most players.** Instead, this repository is the **Symphony R&D Laboratory**, the **beta pipeline for upcoming Emusyne audio breakthroughs**, a **reference benchmark for Xbox emulator developers**, and an **open community forum for everything related to the original Xbox's audio**.

---

## The Forgotten Superpower of the 2001 Original Xbox

Ask any retro gamer what separated the Original Xbox from the PlayStation 2 and GameCube in 2001, and they'll immediately point to the graphics, the built-in hard drive, or Xbox Live. Almost nobody talks about its most outrageous, ahead-of-its-time piece of feature: **the sound chip.**

While the PlayStation 2 and GameCube were still juggling stereo mixes and analog matrix tricks from the 1990s, Microsoft and NVIDIA quietly strapped a **full-blown early-2000s high-end PC sound card and miniature recording studio** directly onto the Xbox motherboard. Powered by the custom **NVIDIA MCPX Audio Processing Unit (APU)**, the same technology that became legendary on the PC as the NVIDIA SoundStorm, the Original Xbox could:

* Mix **up to 256 simultaneous voices** in hardware without breaking a sweat.
* Position sounds in full 3D space around the player using **Sensaura hardware spatialization**, bringing the golden age of PC 3D audio (the Aureal A3D / EAX era) straight into the living room.
* Run **two dedicated 100 MHz Motorola DSP56362 processors** (from the *Symphony* DSP family - hence the name) to synthesize real-time cathedral echoes, underwater acoustics, metallic hallways, and custom developer audio effects on the fly.
* Output **true, real-time, discrete 5.1 surround sound** in every game that asked for it, years before HDMI even existed on home consoles.

For nearly 25 years, Xbox emulation treated this masterpiece like an afterthought. Even Microsoft's own official Xbox 360 backwards-compatibility emulator struggled with audio sync, and upstream Xemu stubbed out half the chip entirely, thereby limiting players to flat stereo, breaking 3D soundstages, and triggering glitches or crashes in dozens of classic games.

**Xemu Symphony was built to unlock the soundscape the Original Xbox always had hiding inside it and prove what 2001 console audio actually sounds like when you unleash the whole chip.**

---

## What Xemu Symphony Is Today

Now that Symphony's audio architecture has graduated into **[Emusyne](https://github.com/raddad772/emusyne)**, Xemu Symphony serves four specific roles:

1. **The Symphony Beta Pipeline (R&D Lab for Emusyne):**
   Every radical new audio idea starts right here. Xemu Symphony is where we reverse-engineer obscure MCPX behaviors, prototype experimental audio pipelines, break things, and iterate fast. Features only graduate into **Emusyne** as first-class native capabilities once they have survived rigorous testing and hardware-proven verification here first.
2. **An Open Benchmark & Reference Standard (`libapucap` + `Symphony-DAQ`):**
   Xemu Symphony ships with native, lock-free diagnostic audio instrumentation (**`libapucap`**) built for the **[Symphony-DAQ](https://github.com/Symphonetics/symphony-daq)** analysis suite. Any Xbox emulator developer, or curious enthusiast, can capture bit-exact internal 6-channel audio, host output waveforms, and sub-millisecond timing telemetry to measure their own audio stack against a known baseline.
3. **A Living Research Archive:**
   New reverse-engineering discoveries, writeups, and Xbox audio deep-dives will continue to be published directly to this repository for the foreseeable future.
4. **An Open Forum for Original Xbox Audio:**
   Have a weird audio question about a specific Xbox game, a theory about how a title uses DirectSound or I3DL2, or an audio mystery that has nothing to do with Xemu at all? **Open an Issue or Discussion here anyway.** This repo is an open clubhouse for anyone fascinated by Original Xbox audio.

---

## Coming Soon in the Symphony Lab

Two major groundbreaking audio R&D efforts are actively in development, landing on Xemu Symphony first before graduating to Emusyne:

* **True Height Channels for Dolby Atmos:** Right now, our Windows Spatial Audio pipeline delivers a razor-sharp 6-channel static surround bed directly to Dolby Atmos and DTS:X. Next, we are researching how to lift Xbox 3D positional sound sources off the horizontal plane and feed **true overhead height channels** into modern Atmos setups.
* **Reverse-Engineering the XDK I3DL2 Reverb Signature:** Decoding the standard Microsoft XDK I3DL2 environmental reverb parameters so our lightweight High-Level Emulation (HLE) reverb engine can reproduce authentic room acoustics per-scene, bringing near-LLE (Low Level Emulation) environmental depth to low-power devices and handhelds without paying the CPU tax of full DSP emulation.

---

## What Makes Symphony Sound So Different?

* **Native Dolby Atmos & Windows Spatial Audio** (Windows only - macOS Spatial Audio coming soon) **New in `release5`:**
  Bypasses SDL3's host audio layer completely and delivers all 6 discrete Xbox channels in pure **32-bit floating point** straight into Windows' `ISpatialAudioObjectRenderStream`. Flip one toggle and Windows automatically renders the soundstage for **Dolby Atmos**, **Windows Sonic for Headphones**, or **DTS:X** with sub-millisecond timing jitter and zero intermediate downmixing.
* **Lossless Discrete 5.1 Surround Sound Out of the Box:**
  Includes a reverse engineered open-source Encode Processor micro-kernel (`symphony_ep_rom.h`) that taps uncompressed, lossless 6-channel audio straight out of the console's mixer, **no proprietary Dolby firmware dump required.** Experience 2001 Xbox surround sound as if the console had HDMI LPCM all along.
* **Built-In 3D Binaural Downmixing for Headphones (`hle_binaural.h`):**
  No Atmos license, no surround sound card, and no messy third-party audio routing required. Symphony's built-in 5.1-to-2.0 binaural engine uses Woodworth interaural time delays, a 4.8 kHz front presence shelf, a 3.2 kHz rear pinna notch, and a `double`-precision 90 Hz LFE filter to turn ordinary stereo headphones or IEMs into a convincing 360-degree soundstage.
* **Accurate Live HLE Reverb (`hle_freeverb.h`):**
  Need maximum performance on a handheld or older CPU? Uncheck *Hardware DSP Effects* and Symphony's automatic live Freeverb engine takes over at **~3% of full LLE DSP CPU cost**, intelligently isolating real reverb sends, balancing wet/dry room acoustics on the fly, and keeping game audio drivers synchronized with zero freezes. (Manual sliders stay out of your way unless you want to override the settings.)
* **Fixes Years of Long-Standing Xbox Audio Bugs:**
  Resolves all the core Motorola DSP56362, circular scratch DMA, and Voice Processor bugs that are behind static, ringing, swapped channels, and missing SFX/BGM in upstream Xemu (including long-standing upstream issues [#904](https://github.com/xemu-project/xemu/issues/904), [#380](https://github.com/xemu-project/xemu/issues/380), [#332](https://github.com/xemu-project/xemu/issues/332), and [#566](https://github.com/xemu-project/xemu/issues/566)), alongside curated community-sourced x87 FPU and NV2A performance fixes.
* **Historical Preservation Modes (For Audio Archaeologists):**
  Want to hear exactly how the Xbox sounded with the Dolby psychoacoustic model? Symphony still supports **Dolby Digital 5.1 AC-3** using our public-domain `ep_yrom.h` A/52A math table, just bring your own license by inserting the proprietary microcode (`dolby_ep.bin`). Plus **Dolby Pro Logic II (Lt/Rt)** matrix encoding for historians, academics, and the morbidly curious who have the means to decode it.

---

## Quick Start: Using Xemu Symphony

Open Xemu Symphony, go to **Settings -> Audio**, and match your setup below:

| What You're Listening On | Listening Device | Xbox Audio Mode (EEPROM) | Windows Spatial Audio | What You Get |
| :--- | :--- | :--- | :--- | :--- |
| **Dolby Atmos, DTS:X, or Windows Sonic for Headphones** *(Highly recomended - Windows 10/11 only, macOS Spatial Audio coming soon)* | *Any* *(Endpoint managed by Windows)* | `Surround (5.1)` | **ON** | **Native 6-Channel 32-Bit Float Static Bed:** Bypasses SDL3 and feeds all 6 Xbox channels directly into Windows Spatial Sound. |
| **Regular Stereo Headphones / IEMs** *(No Atmos or on Linux / macOS)* | `Headphones` | `Surround (5.1)` | **OFF** | **3D Binaural Virtual Surround:** Real-time 5.1-to-2.0 HRTF spatialization with front presence & rear pinna cues. |
| **5.1 Home Theater (AVR), 5.1 Soundbar, or 5.1 Sound Card (Creative SBX / HeSuVi)** | `5.1 Passthrough` | `Surround (5.1)` | **OFF** | **Lossless 6-Channel 5.1 LPCM:** Discrete Front L/R, Center, Subwoofer, and Rear L/R directly over SDL3. |
| **Desktop Stereo Speakers / TV Speakers** (Front facing only) | `Speakers` | `Stereo (2.0)` | **OFF** | **Authentic 2001 Speaker Stereo:** Original Xbox stereo mix with Sensaura front-speaker crosstalk cancellation (XTC). |
| **Pure Uncolored Headphones** *(Games with dedicated headphone mixes like Doom 3)* | `Headphones` | `Stereo (2.0)` | **OFF** | **Pure 2.0 Stereo:** Clean stereo mix with Sensaura XTC completely bypassed. |
| **Laptops, Thin TVs, 2.0 Soundbars, or Omnidirectional Speakers** | `Speakers` | `Surround (5.1)` | **OFF** | **ITU-R BS.775 5.1-to-2.0 Fold-Down:** Folds all 5 full-range surround channels into clean, $C^1$-limited stereo with zero Sensaura XTC phase distortion. |

> **Tip:** Changing **Xbox Audio Mode (EEPROM)** automatically updates your EEPROM image (`0x98`) with a recalculated checksum (`0x60`). You must restart the game once for the Xbox to read the new setting. Switching **Windows Spatial Audio**, **Listening Device**, or **Hardware DSP Effects (LLE vs. Automatic HLE Reverb)** works **live in-game** without restarting!

### LLE Mode vs. Automatic HLE Reverb Mode
* **LLE Mode (`Hardware DSP Effects` ON):** Executes authentic game-uploaded Motorola DSP56362 microcode for full silicon-accurate reverb and custom effects. Recommended on modern desktop CPUs and required for titles that route dry sound effects through custom DSP chains.
* **HLE Mode (`Hardware DSP Effects` OFF):** Engages **Automatic Live HLE Freeverb**, adapting room size, damping, and wet/dry balance automatically per game at ~3% of LLE DSP CPU cost. Uncheck *Automatic Live Reverb* if you want to dial in the settings yourself by using the manual sliders.

---

## Capturing Reference Audio Telemetry (`Symphony-DAQ`)

Want to inspect channel levels, measure clock drift/jitter, or benchmark another Xbox emulator against Symphony? Set `SYMPHONY_CAPTURE_DIR` before launching Xemu Symphony (zero overhead when unset):

```powershell
$env:SYMPHONY_CAPTURE_DIR = "C:\captures\my_test_run"
.\xemu.exe
````

When you exit (or switch audio backends live in-game, which automatically saves separate `_seg2`, `_seg3` bundles), Xemu Symphony writes:

*   `source.wav` - Bit-exact 6-channel 48 kHz 32-bit float internal APU output (`WAVE` order: `FL, FR, FC, LFE, RL, RR`).
    
*   `device.wav` - Exact host playback stream (32-bit float 6ch in Windows Spatial Audio, 16-bit PCM in SDL3).
    
*   `events.csv` & `bundle.json` - Sub-millisecond callback pacing, underrun counters, and layout metadata ready for `symphony-daq inspect` and `symphony-daq compare`.
    

## Technical Deep Dive & Porting Guide

For emulator developers, preservationists, and technical readers who want the full breakdown of the MCPX APU pipeline, including word-aligned circular scratch DMA (`dsp_dma.c`), GP mixbuffer scratch isolation (`b < 2`), unconditional VP 3D HRTF submix routing, the Encode Processor `symphony_ep_rom.h` micro-kernel, and all rest of the technical minutiae, read [`docs/MCPX_SYMPHONY_ARCHITECTURE_AND_PORTING.md`](https://github.com/Symphonetics/Xemu-Symphony/blob/master/docs/MCPX_SYMPHONY_ARCHITECTURE_AND_PORTING.md).

An upcoming developer diary will also chronicle the full story from academic curiosity to digital archaeology, including how I reverse-engineered one of the [last missing ROMs in the Original Xbox's 25-year history](https://archive.org/details/dolby_ep).

## Curated Non-Audio Fixes Included

Because certain upstream Xbox emulation bugs outside the APU directly manifest as broken audio (such as x87 precision loss zeroing out 3D voice attenuation) or frame-time audio stutters, Xemu Symphony includes five vetted community fixes outside the audio stack:

1.  `target/i386: Preserve x87 load precision` (_Korze Warrior_) - Fixes 80-bit x87 precision loss behind missing audio in titles like _The Lord of the Rings: The Third Age_.
    
2.  `Translator: end the block after fldcw only when the precision bit changes; stop using pc-relative blocks` (_Community PR_) - Eliminates translation block thrashing on guest FPU control-word toggles.
    
3.  `i386/tcg: stub rdpmc to return 0 instead of raising #UD` (_EqUiNoX_) - Prevents guest crashes on performance-counter reads.
    
4.  `nv2a: Add lock-free fast path for fence polling reads` (_Tovarichtch_) - Eliminates BQL contention during GPU fence polling.
    
5.  `nv2a/gl: upload S3TC textures without decompressing them` (_Tovarichtch_) - Eliminates CPU-side S3TC decompression stalls.
    

## Building from Source

### Prerequisites

*   **OS:** Windows 10/11 (64-bit required for Windows Spatial Audio), Linux (`x86_64` / `ARM64`), or macOS
    
*   **Toolchain:** GCC or Clang supporting ISO C11, C++17, and C++20 (for the `libapucap` bridge and Windows Spatial Audio backend)
    
*   **Build Environment (Windows):** MSYS2 MinGW-w64 (**`MINGW64`** shell)
    

### Compile & Package

Bash

```
cd xemu
./build.sh
```

The compiled executable is generated at `./build/qemu-system-i386w.exe` and packaged into `./dist/xemu.exe`.

## Roadmap & Release History

*   \[x\] **Alpha 1 -> Alpha 4:** Initial 6-channel surround tap, EEPROM audio parser, and Motorola DSP56362 24-bit AGU / stack / loop accuracy fixes.
    
*   \[x\] **Beta 1 -> Beta 5:** Public domain ATSC A/52 `ep_yrom.h` generation, open-source `symphony_ep_rom.h` micro-kernel (zero external ROM dependencies), and 32-byte pre-decoded DSP IR cache.
    
*   \[x\] **Beta 6 -> Beta 8:** 2:2:2 Audio Matrix, 5.1-to-2.0 Binaural HRTF headphone downmixer, HLE Freeverb engine, hybrid GP heartbeat, and VP LUT/SGE/ADPCM caching.
    
*   \[x\] **General Releases (`release1` -> `release4`):** Word-aligned circular scratch DMA (`dsp_dma.c`), GP mixbuffer scratch isolation (`b < 2`), unconditional VP 3D HRTF submix routing, 8-point Lagrange resampler, 120 Hz LFE filtering, curated x87/NV2A fixes, and portable developer documentation.
    
*   \[x\] **Release 5 (`release5` = Current):** Native Windows Spatial Audio 6-channel static bed (Dolby Atmos / DTS:X) with live switching, automatic live HLE Freeverb, binaural HRTF acoustic model upgrade, and built-in `libapucap` capture bridge for `Symphony-DAQ`.
    
*   \[ \] **In Development (R&D Lab -> Emusyne Pipeline):**
    
    1.  True height channels / dynamic overhead object spatialization for Dolby Atmos.
        
    2.  Reverse-engineering the standard Microsoft XDK I3DL2 reverb signature for silicon-faithful HLE reverb.
        
    3.  Continued hardware A/B validation and published Xbox audio research writeups.
        

> This fork tracks downstream of Xemu and uses GitHub CI to merge upstream updates that do not collide with the custom MCPX ACI/AC'97/APU codebase. The rolling Canary Build (`canary-rolling`) stays current with upstream Xemu, while tagged releases mark verified Symphony R&D milestones.

## AI Disclosure

Feel free to read the full story [over here](https://github.com/Symphonetics/Xemu-Symphony/blob/master/AI_DISCLOSURE_LOG.md). Suffice it to say this entire project started **_because_** an AI told me it wasn't technically possible, so I built it out of spite anyway.

Earlier in development I leaned on LLMs to help draft changelogs and documentation during heavy coding sprints so details wouldn't fall through the cracks. As the research matures into long-form writeups and developer diaries expect plenty more human-written deep dives directly from me.

## License & Attribution

This project is licensed under the **GNU General Public License v2.0 (GPLv2)**.

*   **Xemu Symphony APU Architecture, `symphony_ep_rom.h` Micro-Kernel, HLE Freeverb, Binaural HRTF, Windows Spatial Audio Backend & `libapucap` Bridge:** Copyright (c) 2026 Will Bonnett (Dual-licensed under MIT or GPL-2.0-or-later)
    
*   **Xemu Emulator & Base MCPX Implementation:** Copyright (c) 2020-2026 Matt Borgerson, espes, Jannik Vogel, and Xemu contributors
    
*   **Motorola DSP56001 Interpreter Foundation:** Copyright (c) 2001-2008 ARAnyM developer team, Thomas Huth
    
*   **ATSC A/52 Mathematical Constants (`ep_yrom.h`):** Public Domain / ATSC Standard A/52A
    

## Special Thanks

#### A huge thanks to all the humans who helped turn a research obsession into a real milestone for Original Xbox preservation:

*   **@raddad772 (Dave)** - Even though you've been building [Emusyne](https://github.com/raddad772/emusyne) for way longer, it has been awesome watching your project go from early experiments to the new gold standard for Original Xbox emulation and even more rewarding to integrate Symphony into Emusyne's native audio stack. Huge credit to your own independent APU and DSP research, whose code commits and silicon-accurate insights also leveled up Xemu Symphony along the way (including but not limited to out-of-range GP/EP scatter-gather safety, multipass VP voice ordering, 8-point Lagrange resampling, and EP LFE filtering).
    
*   **@Triticum0 (Arthur)** - For the impressive amount of work you put into studiously testing a substantial amount of the entire Xbox game library and noting every edge case and upstream correlation. You and the other testers easily shaved months of blind bug hunting off this project.
    
*   **@Mainkill1** - Thanks for the late-night conversations that sustained me through yet  another all-nighter and for the four clean VP/APU commits integrated into Symphony (mono voice resampling, decoded ADPCM block caching, lockless SGE descriptor caching, and safe DSP quiesce before snapshot load).
    
*   **The Emulator Development (`r/emudev`) Discord** - Everyone is doing genuinely awe-inspiring emulator work in that server. Big thanks to **Adamillo** for relentlessly testing builds and pushing for performant HLE audio solutions that forced me to think outside the box and push the state of the art, and shout out to **Allkern (Lycoder)** for always keeping tabs on us in the `#xbox` channel. Be sure to check out his PS2 emulator, [Iris](https://github.com/allkern/iris).
    
*   **My Wife** - The best for last, not just for putting up with my project (and every time I said the last release would be my final one), but because as a professional violinist she brought trained, unbiased ears to A/B test every acoustic tweak until it sounded right. I promise you will never have to listen to the _Halo 2_ sound test or the opening of _Doom 3_ for the 19th time ever again.