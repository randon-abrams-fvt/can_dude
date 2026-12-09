# CAN Dude architecture

Status: target design with an initial offline implementation; not a
compatibility guarantee.

## Implementation checkpoint

The repository now has a C++20/CMake core, a DBC inspector, a background
loopback simulator and an ImGui/ImPlot UI with a Win32/DX11 entry point.
dbcppp is pinned to 3.8.0 with XML and utility targets disabled. The supplied
DBC loads as 61 messages and 335 signals; it uses `GenMsgCycleTime`, which this
implementation interprets in milliseconds, not a universal J1939 timing rule.
Basic multiplexing and integer signals are supported; extended multiplexing,
floating-point signals, and non-Classical-CAN payloads are explicitly unavailable.

The Engine talks to a `Transport` (`include/can_dude/transport.hpp`) built by an
injectable factory. `LoopbackTransport` echoes sent frames. `PcanTransport`
drives PCAN-Basic 5.1.0.1194 through a small `PcanApi` function table with
mirrored constants, so portable code never includes `PCANBasic.h`. Only
`src/platform/pcan_api_windows.cpp` loads `PCANBasic.dll` (default search path,
then the `CAN_DUDE_PCAN_DEV_DIR` developer fallback) and it is compiled only on
Windows. Receive faults are fatal: the Engine disconnects and reports
`Snapshot::error`. Frames whose IDs are not in the DBC are traced but not
decoded.

The PCAN path is unit-tested against a fake `PcanApi` only. It has not been run
on Windows or against real hardware, and the Windows loader has been
compile-checked with a MinGW cross compiler but never executed. DBC
Save/Save As is still a target feature. Per-DBC configuration persistence and
adapter, baud and connect/start controls exist. Core and headless UI validation
run without hardware; the Windows graphics backend still requires validation
on Windows. See the README for build instructions and current limitations.

## Goals and scope

CAN Dude is a new Windows desktop application for working with CAN networks.
The first release targets Classical CAN over PCAN, live trace, DBC-based decoding
and simulation, and signal plotting. It will not include a licensing system.
Trace logging, MDF logging, trace replay, and custom-message playback are
deferred. The initial scope is one active channel and one loaded DBC; CAN FD
and multiple channels or DBCs are deferred.

The UI direction is C++20 with CMake, Dear ImGui docking, ImPlot, and a
Win32/DirectX 11 backend. These are design targets based on the supplied UI
reference, not descriptions of the existing wxWidgets application. Exact
dependency versions, packaging, and third-party license review are open.

### Distribution requirement and deferred packaging work

The final application should be distributable as a single executable that
engineers can copy to another supported Windows machine. Bundle application
assets and dependencies wherever licensing and technical constraints permit;
do not require a separate font installation. The UI font is Roboto Mono Nerd
Font Mono Regular, embedded in the Windows executable.

- [ ] Validate a self-contained Release build on a clean Windows machine:
  statically link eligible application libraries and the C++ runtime, retain
  required license notices, and check runtime DLL dependencies.
- [ ] Decide how to redistribute PCAN-Basic under its license and document
  Windows and PCAN hardware-driver prerequisites. OS components and installed
  hardware drivers cannot be assumed to travel inside a user-mode executable.
- [ ] If required dependencies cannot be delivered reliably in a single
  executable, build an installer with the necessary runtime dependencies.
  Installer implementation is explicitly deferred.

The current offline build still requires dbcppp's DLL beside the executable.
Embedding the font does not yet satisfy the full final distribution goal.

## Behavioral requirements

- Load ordinary DBC files without requiring CANdoot-specific attributes.
- Initially decode all DBC messages and simulate none. Users can change
  decoding and simulation selections independently.
- Ignore legacy CANdoot-specific selection attributes when determining
  selections. Preserve standard DBC semantics and useful standard metadata.
- Save selections and simulation settings in an application-owned, per-DBC
  configuration. Selection controls do not require changes to the DBC.
- Connection and Start/Stop do not require a DBC, so a raw trace works with
  none loaded. Enabled simulation messages transmit only while a channel is connected and
  the user has pressed Start. Restored enabled selections stay idle until
  then; disconnecting also stops. Show the enabled, connected and running
  state clearly.
- Use a DBC-provided start value where available; otherwise start at zero.
  If a value cannot be encoded, report the error and do not transmit the
  affected message until it is corrected.
- Use a cycle time from the DBC where available, otherwise default to 250 ms.
  Allow users to edit and explicitly save cycle times into the DBC using Save
  or Save As, warning before overwriting an existing file.
- Report connection, parsing, configuration, encoding, and transmission errors
  to the user rather than presenting failed operations as successful.

## System overview

```text
                 UI thread: Dear ImGui / ImPlot
  Connection | DBC & selections | Trace | Simulator | Plots
                         |
                Application controller
                  /      |       \
     project/config   DBC model   transport service
                          |           |
                     codec and     PCAN adapter
                     selection     (or test adapter)
                          |
      RX: adapter -> frame distribution -> trace / decode -> plots
      TX: simulation -> encode -> transmit service -> adapter
```

Arrows describe proposed responsibilities and data flow, not the current
application's proven internal wiring. UI panels issue commands and render
snapshots; they do not call the PCAN SDK, parse DBC files, or run simulation
loops directly.

## Component responsibilities

| Component | Responsibility |
|---|---|
| Application controller | Own component lifetimes, coordinate commands and state, and surface status and errors. |
| Transport service | Manage adapter discovery, connection, receive, send, shutdown, and status. Expose vendor-independent frame and error types. |
| PCAN adapter | Isolate PCANBasic-specific discovery, channel setup, frame conversion, and error mapping. The supplied SDK readme identifies 5.1.0.1194; deployment and hardware remain unverified. |
| DBC service | Parse and validate a DBC through dbcppp into an immutable model, including message identity, signal layout, byte order, signedness, scaling, units, and supported multiplexing. |
| Selection and project configuration | Maintain independent decode/simulate selections and per-message simulation settings; load and save application-owned configuration without editing the DBC. |
| Decoder | Match received frames to DBC messages and decode selected messages into typed signal samples. Keep raw frames available even if decoding fails or is disabled. |
| Simulator | Hold signal values and scheduling settings, encode enabled messages, and request transmission while connected. |
| Trace | Display raw traffic and relevant status independently of decoding selection. Filtering and retention are application settings, not DBC tags. |
| Plot service | Retain bounded, timestamped samples for user-selected decoded signals and provide snapshots to ImPlot. |
| UI panels | Display state and issue commands; keep rendering and graphics operations on the UI thread. |

Use an injected transport interface and a deterministic in-memory test
adapter so decoding, scheduling, and UI-facing state can be exercised without
hardware. A loopback adapter is a development aid, not proof of PCAN behavior.
`PcanTransport` and the Engine's fault handling are tested this way.

## Data flow and ownership

### Receive

1. The transport worker receives a frame and records its channel, CAN ID,
   standard/extended ID format, payload, flags, and timestamp information.
2. A frame distributor independently feeds trace and the decoder. A
   single-consumer queue must not be shared as if each consumer receives every
   item.
3. The decoder matches on channel and frame identity, subject to the active
   decode selection, and emits decoded samples and explicit decode errors.
   The trace retains the raw frame regardless of decode outcome.
4. Plotting consumes selected samples. UI panels read bounded snapshots;
   background workers do not mutate ImGui state.

Timestamp origin and precision depend on the adapter; preserve that provenance
and define conversions explicitly before combining time series. CAN FD,
remote/error frames, extended multiplexing, and specific DBC dialect coverage
require explicit capability and compatibility decisions.

### Simulation and transmit

1. The user enables messages, connects a channel and presses Start. Enabled
   messages then transmit, including selections restored from a saved
   configuration.
2. A scheduler uses a monotonic clock and the active configuration to decide
   when messages are due. A codec encodes values using the loaded DBC; invalid
   or unencodable values are reported.
3. The transmit service submits frames to the adapter and reports the result.
   Queue acceptance and adapter-reported send success are distinct; neither
   alone proves that another device received the frame.
4. Disabling a message, disconnect, configuration replacement, or shutdown
   stops scheduling affected messages and prevents stale pending simulation
   frames from being sent afterward. In-flight adapter calls and their
   completion must be handled explicitly. A replacement configuration may
   independently enable new messages and start their transmission if connected.

Use a 250 ms default when a message has no usable cycle time. A DBC cycle-time
attribute supplies timing, not permission to transmit. The user expects a
J1939-related standard parameter to provide cycle times. The supplied sample
contains `GenMsgCycleTime`; the first implementation supports its conventional
millisecond interpretation. This does not establish a general J1939 timing
inference.

### Threading, limits, and shutdown

The UI thread owns GUI and graphics resources. Transport receive and
simulation scheduling run independently of rendering; their interfaces
exchange immutable data or synchronized snapshots. Define ownership and
ordering for connection state, configuration changes, and send operations
before implementation, including whether the PCAN SDK requires serialized
calls.

Queues and histories need explicit size limits and policies. A slow trace or
plot consumer must not silently block other consumers indefinitely: record
and display dropped-item counts or other backpressure errors. Transmit queues
must reject or report overload instead of silently discarding commands.
Shutdown stops producers, wakes waiting workers, joins them, then releases
adapter and UI resources; disconnect and repeated connect/stop must be safe.

## DBC and configuration model

Keep the in-memory parsed DBC model immutable between explicit loads or edits.
Place user selections and simulation settings in a separate, versioned per-DBC
configuration. At minimum it needs the DBC reference/identity, independent
per-message decode and simulation choices, and simulation values and timing
when configured. The exact storage format and file location are undecided.
Cycle-time changes can also be explicitly saved to the DBC through Save or
Save As; warn before overwriting. DBC writing must preserve unrelated
definitions and metadata, and errors must be visible. Validate that the chosen
parser/writer supports safe round trips before implementing DBC saves.

Message identity must distinguish at least standard and extended IDs, and
account for channel/network context where relevant. A name alone is not a
reliable key. Store enough DBC identity to detect a changed or replaced file;
on mismatch or missing/ambiguous messages, ask the user to review what could
not be restored rather than silently applying choices to a different message. Since
restored simulation selections can trigger automatic transmission, make
their state and any conflicts visible. Save via a recoverable, atomic
replacement where supported; report read, write, and schema-version errors.

DBC parsing and encoding should preserve standard signal behavior, including
bit layout, byte order, signedness, scale/offset, and supported multiplexing.
`GenSigStartValue` and other non-selection metadata may be relevant; how to
use them is separate from the decision to ignore CANdoot selection tags.
Unsupported or malformed constructs must be identified, not silently
interpreted as supported.

## Initial UI design

- **Connection:** discover adapters, select channel/settings, connect and
  disconnect, and show errors and connection state.
- **DBC and messages:** select a DBC through a native file explorer dialog;
  list messages with separate decode and
  simulation controls, searchable/filterable as needed; expose configuration
  save/load and conflicts.
- **Live trace:** show raw frames with channel, direction, identity, payload,
  timestamp and drop/error indicators; provide display filtering.
- **Simulation:** show enabled messages, values, timing, automatic-transmit
  and connection state, and transmission errors. Let users disable messages.
- **Plots:** choose decoded signals and show bounded time-series data.

The arrangement, keyboard workflow, bulk selection behavior, and visual
theme are proposals to refine, not a commitment to a specific screen layout.

## Verification strategy

- Unit tests for DBC parsing integration and codec behavior using small,
  nonproprietary fixtures: standard/extended IDs, scaling, signed values,
  byte order, multiplexing and invalid input within the chosen support scope.
- Configuration tests for defaults, independent selections, legacy-tag
  independence, save/load, schema errors, and changed/missing DBC messages;
  test DBC cycle-time Save/Save As and preservation of unrelated content.
- Deterministic fake-adapter and fake-clock tests for fan-out, bounded queues,
  schedule timing, automatic transmit on enable/connect/restore, disabling,
  disconnect, errors, and shutdown.
- UI and hardware integration tests after the required Windows environment,
  PCAN SDK, representative data, and separate execution/hardware authorization
  are available. No current runtime compatibility is claimed.

## Open decisions

1. Per-DBC configuration. Implemented as a versioned text file in the user
   config folder, named from the DBC's full path, with a content hash for
   change detection and ID-plus-name matching on restore. Still open:
   relocating or renaming a DBC (the path-derived key then finds no config),
   a stronger hash than FNV-1a, and DBC changes made through the app.
2. PCANBasic.dll deployment, adapter model, distribution, licensing,
   channel capabilities, timestamp
   semantics, and Windows build/deployment.
3. dbcppp writer integration and faithful round-trip behavior; expansion of
   supported DBC dialects and multiplexing variants.
4. Hardware simulation live editing behavior and scheduler precision. The
   loopback implementation applies edits immediately and skips missed periods.
5. Trace display and plot retention limits, overload policies, and UI
   workflows. The user deferred trace logging; that does not decide the
   in-memory live trace retention policy.

## Basis and limitations

This design incorporates static findings from the supplied CANdoot Pro
executable and CAN library, plus the user's replacement requirements.
The separate investigation report and evidence bundle remain with the
original analysis workspace; they are not shipped in this repository.
Static analysis established distinct trace, decoder, simulator, replay and
custom-player components and application-specific DBC attribute handling, but
did not establish full decode, scheduling, receive fan-out, or error semantics.
No application execution, network traffic, or hardware interaction was
performed for that investigation.

The user supplied a representative DBC and the PCAN-Basic SDK under the
analysis workspace's `resources/` directory. The SDK readme identifies version
5.1.0.1194. The adapter model has not yet been provided. Neither SDK binaries
nor the original application have been executed.
