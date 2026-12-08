# NUKE v1.0.0

Extreme bitcrusher and digital distortion by polS Software. Windows 10/11 x64, VST3.

## Install

Extract the VST3 release ZIP and copy the entire `NUKE.vst3` folder into your DAW's VST3 scan location. The standard Windows location is `C:\Program Files\Common Files\VST3`. Rescan plugins in your DAW and add NUKE as an audio effect.

## Controls

- **Nuke** blends in progressive clipping, saturation, quantization and wavefolding.
- **Bit Depth** reduces amplitude resolution from 24 bits to 1 bit.
- **Sample Rate** uses sample-and-hold from 100 Hz up to the host sample rate. Native captures every sample.
- **Mix** blends dry and processed audio.
- **Out** applies final gain from -24 to +12 dB. The two bars show the output peak in dBFS.
- **Power** bypasses processing and output gain. Double-click a knob to reset it.

The default settings pass audio through at unity. NUKE supports mono and stereo input/output and reports zero latency.

## Build from source

Extract the source ZIP. Use Visual Studio 2022 with Desktop development with C++ and CMake 3.22 or later.

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --target NUKE_VST3
```

CMake fetches JUCE 8.0.12 by default. To build with a local checkout, add `-DJUCE_DIR=C:/path/to/JUCE` to the configure command. The compiled bundle is in `build/NUKE_artefacts/Release/VST3`.
