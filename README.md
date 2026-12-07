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
- Background loopback scheduling independent of rendering, per-message controls,
  physical signal editing, recent TX/RX trace, and a selected-signal plot.
- Explicit validation errors for unencodable values, malformed definitions,
  and unsupported messages. Missed simulation periods are skipped, not burst.

**This is not yet a PCAN-connected application.** PCAN transport, persistent
per-DBC configurations, and DBC cycle-time Save/Save As remain to be implemented.
The supplied PCAN SDK and example DBC remain external resources; neither is
copied into this repository or distributed by this build.

## Build on Windows

Requires Visual Studio 2022 with Desktop development with C++, a Windows SDK,
CMake 3.24+, Git, and network access on the first configure.

```powershell
cmake --preset windows-debug
cmake --build --preset windows-debug --parallel 2
ctest --preset windows-debug
.\build\windows\Debug\can_dude.exe
```

`windows-release` is also available as a build preset. dbcppp's runtime DLL is
built beside the executables. Windows backend execution must be verified on
Windows; the development-host tests do not establish DirectX or PCAN operation.

Enter the full path to a DBC in **Workspace** and click **Load DBC**. Select
a message to edit its physical signal values, enable its simulation checkbox,
and connect loopback. Enabling while connected also starts simulation
automatically. Use **Plot** beside a signal to capture its decoded values.
No operation in this version opens hardware or sends physical CAN frames.

The demo keeps the latest 1024 trace entries and 2048 points for one selected
plot and reports removed-item counts. These are development limits, not the
final retention policy. Disconnect before replacing a database if you want to
inspect its final state; loading a new DBC resets the loopback session.

## Portable build and tests

Requires a C++20 compiler and standard library supporting `std::jthread`,
CMake, Git, and Ninja.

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

Unknown frame IDs are reported by the core API, not decoded as another
message. Extended multiplexing, floating-point DBC signals and payloads over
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

The supplied PCAN-Basic readme identifies version 5.1.0.1194 and restricts use
to PEAK/OEM hardware. Its EULA and deployment must be reviewed before enabling
PCAN transport or distributing its files.

See [docs/architecture.md](docs/architecture.md) for the target design and
the distinction between that design and this initial implementation.
