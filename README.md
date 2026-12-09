# CAN Dude

C++20 CAN desktop application under development. The first working slice is
an offline DBC browser and loopback simulator, with a portable tested core
and a Windows Win32/DirectX 11 ImGui/ImPlot frontend.

## What works now

- DBC loading through a pinned dbcppp revision, with KCD/XML, upstream tools,
  examples and tests disabled. Boost headers come from dbcppp; there is no
  separately deployed Boost runtime.
- Standard/extended Classical CAN identities, integer signal encode/decode,
  signedness, Intel/Motorola layout, scaling, and basic multiplexing.
- Decode-all/simulate-none defaults independent of legacy CANdoot tags.
- `GenMsgCycleTime` timing, with a 250 ms fallback for absent/zero values;
  raw `GenSigStartValue` conversion to physical values, otherwise physical zero.
- A `Transport` layer under the engine: loopback, and a PCAN-Basic transport for
  `PCAN_USBBUS1`..`8` at 50k to 1M. Received frames always reach the raw trace,
  frames not in the DBC are not decoded, and a bus fault disconnects with a
  visible error.
- Background scheduling independent of rendering, per-message controls,
  physical signal editing, recent TX/RX trace, and a selected-signal plot.
- Explicit validation errors for unencodable values, malformed definitions,
  and unsupported messages. Missed simulation periods are skipped, not burst.

**PCAN support is untested on hardware.** The PCAN transport is unit-tested only
against a fake API on Linux. Nothing here has run on Windows or with a real PCAN
adapter, and the Windows DLL loader has only been compile-checked. On non-Windows
hosts, connecting to a PCAN channel reports that PCAN-Basic is only available
on Windows. DBC cycle-time Save/Save As remains to be implemented.
The Windows build loads `PCANBasic.dll` from the normal DLL search path (present
only if a PEAK driver or SDK install put it there), then from the `CAN_DUDE_PCAN_DEV_DIR` CMake
cache variable, which defaults to `resources/pcan_basic/x64` beside this
repository and can be overridden or set empty. The supplied PCAN SDK and
example DBC remain external resources; neither is copied into this repository
or distributed by this build.

## Build on Windows

Install Visual Studio 2022 with the **Desktop development with C++** workload
and a Windows SDK. Also install Git and CMake 3.24 or newer, and make sure
`git`, `cmake`, and `ctest` are available in your terminal. The first configure
downloads the pinned dependencies, so it requires network access. PCAN
hardware and the PCAN SDK are not required for this offline build.

Open PowerShell (or Developer PowerShell for VS 2022), clone the repository,
and enter its root directory:

```powershell
git clone git@github.com:randon-abrams-fvt/can_dude.git
cd can_dude
```

If you already have a checkout, use that directory instead. The PowerShell
scripts locate the repository using their own path, so they also work when
invoked by full path from another directory.

Configure, compile, test, and launch the Debug application, in that order.
Only proceed to the next command if the preceding command succeeds:

```powershell
.\config.ps1 -Debug
.\build.ps1 -Debug
ctest --preset windows-debug
.\build\windows\Debug\can_dude.exe
```

For an optimized Release build:

```powershell
.\config.ps1 -Release
.\build.ps1 -Release
ctest --test-dir build/windows -C Release --output-on-failure
.\build\windows\Release\can_dude.exe
```

`config.ps1` and `build.ps1` default to Debug when no flag is provided.
Passing both `-Debug` and `-Release` is an error. The configure presets share
the Visual Studio build directory; the build flag selects Debug or Release.
Run config before the first build. The scripts stop on CMake failures.

To clean compiled outputs for both configurations:

```powershell
.\clean.ps1
```

Clean preserves CMake's configuration and downloaded dependencies so you can
build again without reconfiguring. It does not delete source files or
resources.

The scripts support Windows PowerShell 5.1 and PowerShell 7. Their focused
tests use a mock CMake command, so they do not compile or clean real outputs:

```powershell
.\tests\build_scripts_tests.ps1
```

dbcppp's runtime DLL is built beside the
executables. Keep that DLL next to the application if you move the build.
Windows backend execution must be verified on Windows; the development-host
tests do not establish DirectX or PCAN operation.

To inspect a DBC without launching the GUI:

```powershell
.\build\windows\Debug\can_dude_inspect.exe "C:\path\to\example.dbc"
```

### Using the application

The **Config** panel drives the workflow. The adapter and run controls work
without a DBC, so you can connect, press Start and watch the raw **Live trace**
with nothing loaded. **Open DBC...** uses the native Windows file picker
(filtered to `.dbc`; cancelling keeps the current database). Loading a DBC
keeps the connection and trace, and adds decoding, simulation and saved
configuration:

1. **Adapter:** choose the CAN adapter and baud rate, then **Connect** or
   **Disconnect**. Loopback ignores the baud rate; PCAN channels use it.
   Settings are locked while connected. A bus fault disconnects and shows the error.
2. **Start/Stop:** enabled once connected. Simulated messages transmit only
   while connected and started. Disconnecting also stops.
3. **Messages:** per-message decode, simulate and cycle-time controls, with
   search and bulk Decode all/none and Simulate none.
4. **Configuration:** **Save configuration** writes this DBC's adapter, baud
   rate, decode/simulate selections, cycle times and edited signal values to
   an application-owned file. Opening the same DBC restores them (an open connection keeps its adapter and baud, with a warning). The status
   shows Saved, Unsaved changes or Not saved yet.

Configurations live in `%APPDATA%\can_dude\configs` on Windows, or
`$XDG_CONFIG_HOME/can_dude/configs` elsewhere; `CAN_DUDE_CONFIG_DIR` overrides
the folder. The file name comes from the DBC's full path, so same-named DBCs in
different folders do not share one. The DBC is never modified. If the DBC
content changed since the save, or a message's ID now has a different name,
the panel shows a warning and restores only messages that still match.
Nothing is saved automatically. Restored simulation selections do not
transmit until you connect and press Start.

Select a message to edit its physical signal values in **Signals and
simulation**. Use **Plot** beside a signal to capture its decoded values.
Connecting to a PCAN channel opens that adapter and Start transmits real CAN
frames onto its bus. This path has not been verified on hardware.

The demo keeps the latest 1024 trace entries and 2048 points for one selected
plot and reports removed-item counts. These are development limits, not the
final retention policy. Disconnect before replacing a database if you want to
inspect its final state; loading a new DBC keeps the connection and trace and resets selections and the plot.

The UI uses **Roboto Mono Nerd Font Mono Regular** at 20 px, embedded in the
Windows executable. No system font installation or external font file is
needed at runtime.

### Distribution target

The final release should be a self-contained executable engineers can copy
to another Windows machine. The current build is **not yet fully
self-contained**: it still needs dbcppp's DLL beside the executable.
Static linking/runtime dependency validation and PCAN SDK redistribution are
remaining work. Windows system components and PCAN drivers will remain
prerequisites. If single-executable distribution is not feasible, an installer
is a deferred work item; it is not being built now.

### Build troubleshooting

- **Command not found:** check that Git and CMake are installed and on `PATH`.
- **PowerShell blocks scripts:** if your organization's policy permits it,
  invoke a trusted script with `powershell -NoProfile -ExecutionPolicy Bypass
  -File .\config.ps1 -Debug` (likewise for build or clean). This applies only
  to that process; do not change machine-wide policy.
- **Visual Studio generator unavailable:** install Visual Studio 2022's C++
  workload and Windows SDK, then reopen the terminal.
- **Dependency download fails:** check network access to GitHub and rerun
  configure. Compilation cannot proceed until configuration succeeds.
- **Executable not found:** confirm the build succeeded and use the matching
  `Debug` or `Release` output directory.
- **dbcppp DLL missing:** run the build again and launch from the output
  directory with the DLL present, rather than moving only the executable.

## Portable build and tests

Requires a C++20 compiler and standard library supporting `std::jthread`,
CMake, Git, and Ninja. Run these commands from the repository root. This
build produces the inspector and tests, not a Linux desktop GUI.

```sh
cmake --preset core-debug -DCAN_DUDE_CHECK_UI=ON
cmake --build --preset core-debug --parallel 2
ctest --preset core-debug
./build/core-debug/can_dude_inspect /path/to/example.dbc
```

`CAN_DUDE_CHECK_UI=ON` compiles the platform-independent ImGui/ImPlot UI and
runs headless UI frames without a window or graphics driver. It does not
compile the Win32 backend on Linux.

Add a local representative-file load test without copying that file:

```sh
cmake --preset core-debug -DCAN_DUDE_SAMPLE_DBC=/absolute/path/to/example.dbc
```

Frames with unknown IDs are traced and ignored by decoding; `Database::find`
still throws for them and `try_find` does not. Extended multiplexing, floating-point DBC signals and payloads over
8 bytes are explicitly unavailable in this slice. Integer UI values use
`double`, so arbitrary 64-bit integers cannot all be edited exactly. DBC
cycle-time units are milliseconds under the supported `GenMsgCycleTime`
convention; it is not inferred as a universal J1939 PGN period.

## Dependencies and licenses

All revisions are pinned in CMake. Preserve upstream license notices when
redistributing; this app's lack of licensing gates does not remove third-party
license obligations. Configure stages notices in the build's `licenses/`
directory; include these with any redistributed binaries.

| Dependency | Pinned version | License |
|---|---|---|
| dbcppp | 3.8.0, `b5206075` | MIT |
| Bundled Boost headers | As supplied by that dbcppp revision | Boost Software License 1.0 |
| Dear ImGui | 1.91.9b docking, `52fe0a05` | MIT |
| ImPlot | 0.17, `4707b245` | MIT |
| Roboto Mono Nerd Font Mono Regular | Nerd Fonts 3.4.0, `fa7b8599` | Upstream Apache 2.0 and Nerd Fonts notices in `assets/fonts/` |

The supplied PCAN-Basic readme identifies version 5.1.0.1194 and restricts use
to PEAK/OEM hardware. Its EULA and deployment must be reviewed before enabling
PCAN transport or distributing its files.

See [docs/architecture.md](docs/architecture.md) for the target design and
the distinction between that design and this initial implementation.
