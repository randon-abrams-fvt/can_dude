# CAN Dude architecture

Status: initial design, not an implementation or a compatibility guarantee.

## Goals and scope

CAN Dude is a new Windows desktop application for working with CAN networks.
The first release targets PCAN connectivity, live trace, DBC-based decoding
and simulation, and signal plotting. It will not include a licensing system.
MDF logging is deferred. Trace replay and custom-message playback are
separate features in the existing application; their inclusion and priority
in the new application remain to be decided.

The UI direction is C++20 with CMake, Dear ImGui docking, ImPlot, and a
Win32/DirectX 11 backend. These are design targets based on the supplied UI
reference, not descriptions of the existing wxWidgets application. Exact
dependency versions, packaging, and third-party license review are open.

## Behavioral requirements

- Load ordinary DBC files without requiring CANdoot-specific attributes.
- Initially decode all DBC messages and simulate none. Users can change
  decoding and simulation selections independently.
- Ignore legacy CANdoot-specific selection attributes when determining
  selections. Preserve standard DBC semantics and useful standard metadata.
- Support saving selections and simulation settings in application-owned
  configuration, separate from the DBC. The intended scope is per project or
  DBC; a per-DBC configuration is a proposed starting point.
- Proposed safety behavior: loading a DBC or restoring a configuration does
  not itself transmit frames; simulation requires a separate, visible user
  start action. Confirm the exact start/stop interaction during design.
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
| PCAN adapter | Isolate PCANBasic-specific discovery, channel setup, frame conversion, and error mapping. The required SDK version and deployment are not yet established. |
| DBC service | Parse and validate a DBC into an immutable model, including message identity, signal layout, byte order, signedness, scaling, units, and multiplexing. Select a parser after validating its license and feature support. |
| Selection and project configuration | Maintain independent decode/simulate selections and per-message simulation settings; load and save application-owned configuration without editing the DBC. |
| Decoder | Match received frames to DBC messages and decode selected messages into typed signal samples. Keep raw frames available even if decoding fails or is disabled. |
| Simulator | Hold user-configured signal values and scheduling settings, encode selected messages, and request transmission only while explicitly running. |
| Trace | Display raw traffic and relevant status independently of decoding selection. Filtering and retention are application settings, not DBC tags. |
| Plot service | Retain bounded, timestamped samples for user-selected decoded signals and provide snapshots to ImPlot. |
| UI panels | Display state and issue commands; keep rendering and graphics operations on the UI thread. |

Use an injected transport interface and a deterministic in-memory test
adapter so decoding, scheduling, and UI-facing state can be exercised without
hardware. A loopback adapter is a development aid, not proof of PCAN behavior.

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

1. The user selects messages, configures values and timing, connects an
   appropriate channel, and explicitly starts simulation. Selection alone
   does not send anything.
2. A scheduler uses a monotonic clock and the active configuration to decide
   when messages are due. A codec encodes values using the loaded DBC; invalid
   or unencodable values are reported.
3. The transmit service submits frames to the adapter and reports the result.
   Queue acceptance and adapter-reported send success are distinct; neither
   alone proves that another device received the frame.
4. Stop, disconnect, configuration replacement, or shutdown stops scheduling
   and prevents stale pending simulation frames from being sent afterward.
   In-flight adapter calls and their completion must be handled explicitly.

Cycle-time defaults and whether relevant standard DBC metadata should suggest
a cycle time remain open. No message is sent merely because a DBC contains a
cycle-time attribute.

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

Keep the parsed DBC immutable and place user choices in a separate,
versioned configuration. At minimum the configuration needs the DBC
reference/identity, independent per-message decode and simulation choices,
and simulation values, timing, and channel mappings when configured. The
exact storage format and project structure are undecided.

Message identity must distinguish at least standard and extended IDs, and
account for channel/network context where relevant. A name alone is not a
reliable key. Store enough DBC identity to detect a changed or replaced file;
on mismatch or missing/ambiguous messages, show the user what could not be
restored rather than silently applying choices to a different message.
Do not silently enable transmission after restoring saved selections. Save
via a recoverable, atomic replacement where supported; report read, write,
and schema-version errors.

DBC parsing and encoding should preserve standard signal behavior, including
bit layout, byte order, signedness, scale/offset, and supported multiplexing.
`GenSigStartValue` and other non-selection metadata may be relevant; how to
use them is separate from the decision to ignore CANdoot selection tags.
Unsupported or malformed constructs must be identified, not silently
interpreted as supported.

## Initial UI design

- **Connection:** discover adapters, select channel/settings, connect and
  disconnect, and show errors and connection state.
- **DBC and messages:** load a DBC; list messages with separate decode and
  simulation controls, searchable/filterable as needed; expose configuration
  save/load and conflicts.
- **Live trace:** show raw frames with channel, direction, identity, payload,
  timestamp and drop/error indicators; provide display filtering.
- **Simulation:** show selected messages, values and timing, with a clearly
  visible start/stop state and transmission errors.
- **Plots:** choose decoded signals and show bounded time-series data.

The arrangement, keyboard workflow, bulk selection behavior, and visual
theme are proposals to refine, not a commitment to a specific screen layout.

## Verification strategy

- Unit tests for DBC parsing integration and codec behavior using small,
  nonproprietary fixtures: standard/extended IDs, scaling, signed values,
  byte order, multiplexing and invalid input within the chosen support scope.
- Configuration tests for defaults, independent selections, legacy-tag
  independence, save/load, schema errors, and changed/missing DBC messages.
- Deterministic fake-adapter and fake-clock tests for fan-out, bounded queues,
  schedule timing, explicit start/stop, disconnect, errors, and shutdown.
- UI and hardware integration tests after the required Windows environment,
  PCAN SDK, representative data, and separate execution/hardware authorization
  are available. No current runtime compatibility is claimed.

## Open decisions

1. Per-DBC versus project configuration identity, location, and reconciliation
   when a DBC changes; multiple DBCs and multi-channel behavior.
2. PCANBasic version, distribution, licensing, channel capabilities, timestamp
   semantics, and Windows build/deployment.
3. DBC parser choice, license, supported dialects and multiplexing variants.
4. Simulation start/stop interaction, cycle-time and initial-value defaults,
   live editing behavior, scheduler precision, and missed-deadline handling.
5. Scope and priority of replay, custom messages, logging, and other features.
6. Trace and plot retention limits, overload policies, and UI workflows.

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
