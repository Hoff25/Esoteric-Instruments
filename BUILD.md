# Building a version

For [Mutantalist 0.4.0](Source/Mutantalist-0.4.0#build-from-source), use the C++17 Windows scripts, the VST3 interface headers or the WebAssembly build. The three editions share the same 48 kHz bank.

For [Alchemist 0.1.0](Source/Alchemist-0.1.0#build-from-source) and [Ritualist 0.1.0](Source/Ritualist-0.1.0#build-from-source), use the included JUCE 9.0.6 archive and set JUCE_DIR to the extracted folder.

For [Friction and Granite](Source/Friction-and-Granite#build), use Python 3.11 or later with the matching HTML in Latest/Browser. Both build offline.

For Anarchist, follow its [Linux cross-build instructions](Source/Anarchist-0.3.1/README.md). It does not use JUCE.

For MUTANT, follow the [Windows, browser and ATtiny85 instructions](Source/MUTANT-0.1.1/BUILD.md). Both players use the same source and sound bank. The browser build needs Python 3.

For the RIFT and Virtualtribe browser editions, use Node.js 24 in the matching Source/Browser folder. Run `node deck/build.mjs` for RIFT (out/Rift-0.1.0.html) or `node web/build.mjs` for Virtualtribe (web/dist/index.html). Neither needs npm dependencies.

Use a short checkout path, Windows x64, CMake 3.25 or newer and Visual Studio 2026 with C++ desktop tools. Select the Code link for your download. Each folder is an independent project. Extract the included JUCE archive and rename its inner folder to JUCE. Place that folder so JUCE/CMakeLists.txt is at the location below, relative to the selected source directory.

| Project | JUCE folder | Extra CMake option |
|---|---|---|
| ACID CORE | external/JUCE | -DEI_BUILD_ACID=ON |
| Esoteric Step 0 | external/JUCE | -DEI_BUILD_APP=ON |
| Percussion Lab | external/JUCE | -DPL_BUILD_APP=ON |
| Feedback Matrix | ../EsotericInstruments/external/JUCE | -DMATRIX_DESKTOP=ON |
| Other instruments | ../EsotericInstruments/external/JUCE | Defaults |

From the selected source directory run these PowerShell commands, adding the option above to the first line.

~~~powershell
cmake -S . -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Release -- /m:1 /nodeReuse:false
~~~

JUCE comes from [upstream revision 654bdbc7](https://github.com/juce-framework/JUCE/tree/654bdbc7a9db0dae90849b44abe91f339e9f0768). The ZIP SHA-256 is eb2b184206c77edf508b323aa8daaaeb59106d9b122ea10d9bc9af4a3c7e99e5.

Callsign Speech uses statistical profiles derived from [Czech Radio news](https://commons.wikimedia.org/wiki/File:News_of_Czechoslovak_Radio_(%C4%8Ceskoslovensk%C3%BD_rozhlas)_from_Prague,_Czechoslovakia_-_Winter,_1936.ogg) and [a 1937 newsreel](https://commons.wikimedia.org/wiki/File:US_Army_Air_Corps_new_uniforms-1937.ogv). Neither recording is included.
