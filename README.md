# Song: Services Over Native Gateways

A zero-dependency C++20 microservice framework with a custom IDL compiler, binary wire protocol, and process-isolated service hosting. Define services in `.song` IDL files, generate type-safe C++, Python and Rust code, and communicate over pipes or TCP with TLS encryption, HMAC-SHA256 security, streaming RPC, and zero-config mDNS discovery.

**826 C++ tests (663 unit + 163 integration), plus the Python and Rust suites | Zero warnings (-Wall -Wextra -Werror) | ~31K lines of C++20**

```song
// calculator.song                     // Write an IDL definition...
namespace calculator;
service Calculator {
    add(i32 a, i32 b) -> i32;
    divide(i32 a, i32 b) -> DivResult;
}
```
```bash
$ songc calculator.song -o output/     # ...generate C++ proxies, interfaces, dispatchers
$ songc --lang python calculator.song  # ...or generate Python clients with type hints
$ songc --lang rust calculator.song    # ...or a Rust module: client proxy, service trait, dispatch
$ songc --scaffold calculator.song     # ...or generate implementation skeletons
```
```cpp
// Client code — same API for local pipes, TCP, or mDNS-discovered services
ServiceManager mgr;
mgr.register_service("calc", "./calculator_service", 1);  // local
auto conn = mgr.connect("calc");
CalculatorProxy calc(conn);
std::cout << calc.add(5, 3) << "\n";   // → 8 (type-safe RPC call)
```

## Contents

- [Features](#features)
- [Architecture](#architecture)
- [Components](#components)
- [Building](#building)
- [Quick Start](#quick-start)
- [IDL Reference](#idl-reference)
- [Network Distribution](#network-distribution)
- [Security](#security)
- [Streaming](#streaming)
- [Cross-Subnet Discovery (Registry)](#cross-subnet-discovery-registry)
- [Integration Test Suite (Sing)](#integration-test-suite-sing)
- [Scaffold Sync](#scaffold-sync)
- [Status](#status)
- [Code Quality](#code-quality)
- [Performance](#performance)
- [Wire Protocol Design Decisions](#wire-protocol-design-decisions)
- [Design Philosophy](#design-philosophy)
- [Cross-Language Wire Compatibility](#cross-language-wire-compatibility)
- [Rust Target](#rust-target)
- [Platform Support & Limitations](#platform-support--limitations)
- [References](#references)
- [License](#license)

## Features

- **Zero Dependencies**: No protobuf, no gRPC, no reflection library. Just POSIX and platform crypto.
- **Full IDL Compiler**: Hand-written lexer, recursive descent parser, semantic resolver, multi-target code generation (C++, Python and Rust)
- **Binary Wire Protocol**: 16-byte fixed headers, version negotiation, capability exchange, `static_assert` on all struct sizes
- **Process Isolation**: Services run as separate processes with crash containment, auto-restart, and hot replacement
- **Three Transport Modes**: Local pipes, explicit TCP, or zero-config mDNS discovery -- all behind a unified API
- **TLS Encryption**: Full mbedTLS 4.x integration with certificate and PSK modes, PIMPL-hidden from public API
- **HMAC-SHA256 Security**: Constant-time verification, transparent decorator over any transport, platform-adaptive crypto (CommonCrypto/OpenSSL)
- **Streaming RPC**: Server-side `StreamWriter` sends incremental chunks, client-side `StreamReader` collects them (or an incremental per-chunk handler). Works over pipes, TCP, HMAC, and TLS. Generated from the IDL `stream` modifier: proxy, `StreamWriter&` interface, and stream dispatcher.
- **Generated Enum Names**: Every IDL enum gets an inline `<Enum>_name()` in the generated header, returning the item name as a string literal (or `"<unknown>"` for a value outside the enum) so enums print as names instead of integers.
- **Property Notifications**: Subscribe to property changes on remote objects. Thread-safe `SubscriptionRegistry` fans out `MSG_PROP_NOTIFY` to all subscribed clients, over pipes and TCP alike.
- **Multi-Client Support**: `run_tcp_multi()` accepts concurrent clients (thread-per-client), all sharing the same object registry and subscription fan-out.
- **Version Negotiation**: Protocol v1.1 with semver major/minor rules, 32-bit capability bitfield (feature + extension + vendor slots), bidirectional `init_ack` handshake, and runtime-toggleable dynamic extensions
- **Object Lifecycle**: Reference-counted remote objects with create/release/property access/method dispatch
- **Scaffold Sync**: Re-running the scaffold generator diffs against existing implementations, reporting new/removed/modified methods

## Architecture

```mermaid
graph LR
    A[".song IDL"] --> B["songc compiler"]
    B --> C["C++ proxies & interfaces"]
    B --> D["Python client proxies"]
    B --> E["Implementation scaffolds"]
    C --> F["Client App"]
    C --> G["Service Process"]
    F <-->|"Pipes / TCP"| G
    G --> H["ServiceRuntime"]
    F --> I["ServiceManager"]
    I -->|"mDNS / Registry"| G
```

```
+------------------+           +------------------+
|   Application    |           |   Application    |
+------------------+           +------------------+
        |                              |
        v                              v
+------------------+           +------------------+
|  Song Runtime    |<-- pipe ->|  Song Runtime    |  (local)
|  (Host Process)  |<-- TCP -->|  (Service Proc)  |  (remote)
+------------------+           +------------------+
        |                              |
        v                              v
+------------------+           +------------------+
|  Generated Code  |           |  Generated Code  |
|  (from .song)    |           |  (from .song)    |
+------------------+           +------------------+
```

## Components

| Component | Purpose |
|-----------|---------|
| **songc** | IDL compiler: `.song` files → C++ headers, Python clients, Rust modules, implementation scaffolds |
| **libsong** | Runtime library: wire protocol, serialization, process management, TCP transport, security |
| **ServiceManager** | Service lifecycle: fork/exec, auto-restart, TCP connections, mDNS discovery |
| **rust/** | The `song` crate: a Rust runtime (client and service) that speaks the same wire protocol. See [Rust Target](#rust-target) |

## Building

### Dependencies

**macOS**: No external dependencies required (CommonCrypto is built-in). Optional: `brew install mbedtls` for TLS.

**Linux (Ubuntu/Debian)**:
```bash
sudo apt-get install build-essential cmake libssl-dev
# Optional:
sudo apt-get install libmbedtls-dev      # TLS encryption
sudo apt-get install libavahi-client-dev  # mDNS discovery
```

**Linux (Fedora/RHEL)**:
```bash
sudo dnf install gcc-c++ cmake openssl-devel
# Optional:
sudo dnf install mbedtls-devel    # TLS encryption
sudo dnf install avahi-devel      # mDNS discovery
```

### Build

```bash
mkdir build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Release
make -j

# Run all tests
ctest --output-on-failure
```

### Which build is this

Every build is stamped with the project version and the git commit it was
built from, read on each build (so a `git pull` followed by a build is
enough):

```bash
./build/songc --version      # songc 1.0.1 (b215c28, 2026-12-10)
```

A program linking `libsong` gets the same from `song::build_info()`
(`version`, `commit`, `date`, `dirty`) and `song::build_string()`
(`song/build_info.hpp`, also in `song.hpp`). `-dirty` after the commit means
tracked files differed from it. What it does not do: a build outside a git
checkout reports `1.0.1 (no git commit)`, the version number is not bumped
per change (the commit is what tells two builds apart; 1.0.1, 12/10/2026, is
the mDNS fix that lets `connect` find a restarted service), and the Python
and Rust runtimes carry no stamp.

## Quick Start

### 1. Define a Service (calculator.song)

```song
namespace calculator;

struct DivResult {
    i32 quotient;
    i32 remainder;
}

service Calculator {
    add(i32 a, i32 b) -> i32;
    subtract(i32 a, i32 b) -> i32;
    multiply(i32 a, i32 b) -> i32;
    divide(i32 a, i32 b) -> DivResult;
}
```

### 2. Generate Code

```bash
./songc calculator.song -o output/
# Generates: output/calculator.hpp (single header with everything)

# Or split into separate files:
./songc --split calculator.song -o output/
# Generates: calculator_types.hpp, calculator_wire.cpp,
#            calculator_client.hpp, calculator_server.hpp

# Generate implementation skeleton:
./songc --scaffold calculator.song -o output/
# Generates: calculator_Calculator_impl.cpp (stub implementation)
# Re-running appends sync report showing new/removed/modified methods
```

Every enum in the IDL also gets a string helper in the generated header:

```song
enum Status { idle, running, stopped }
```

```cpp
// Generated alongside the enum definition and its encode/decode helpers:
inline const char* Status_name(Status v) {
    switch (v) {
        case Status::idle: return "idle";
        case Status::running: return "running";
        case Status::stopped: return "stopped";
    }
    return "<unknown>";
}

std::cout << "state now " << Status_name(job.state) << "\n";  // "running", not "1"
```

The name is the IDL item name verbatim. A value that is not one of the declared
items returns `"<unknown>"`, which is what a flags enum yields for any combined
value: the helper maps single declared values, it does not decompose bitmasks.
Items that alias an existing value are skipped, since only one of them could be
recovered from the value anyway. This is emitted by the default single-header
output; `--split` types headers do not carry it yet.

### 3. Generate Python Client (Optional)

```bash
./songc --lang python calculator.song -o python/
# Generates: python/calculator.py (client proxy with type hints)
```

```python
from calculator import CalculatorProxy

proxy = CalculatorProxy(connection)
result = proxy.add(5, 3)  # Type-safe RPC call
```

For Rust (`./songc --lang rust calculator.song -o src/`, client and service
side), see [Rust Target](#rust-target).

### 4. Implement the Service

```cpp
#include "calculator.hpp"

using namespace song::calculator;

class CalculatorImpl : public ICalculator {
public:
    i32 add(i32 a, i32 b) override { return a + b; }
    i32 subtract(i32 a, i32 b) override { return a - b; }
    i32 multiply(i32 a, i32 b) override { return a * b; }
    DivResult divide(i32 a, i32 b) override {
        return {a / b, a % b};
    }
};

static CalculatorImpl g_calc;

void calc_dispatcher(u16 method_id, Buffer& request, Buffer& response) {
    dispatch_Calculator(g_calc, method_id, request, response);
}

int main() {
    ServiceRuntime runtime;
    runtime.register_dispatcher(kService_Calculator, calc_dispatcher);
    runtime.run();  // Pipe mode (stdin/stdout)
}
```

### 5. Write a Client

```cpp
#include "calculator.hpp"

using namespace song::calculator;

int main() {
    ServiceManager mgr;
    mgr.register_service("calc", "./calculator_service", 1);

    auto conn = mgr.connect("calc");
    CalculatorProxy calc(conn);

    std::cout << "5 + 3 = " << calc.add(5, 3) << "\n";
    std::cout << "10 - 4 = " << calc.subtract(10, 4) << "\n";

    auto div = calc.divide(17, 5);
    std::cout << "17 / 5 = " << div.quotient << " r " << div.remainder << "\n";
}
```

## IDL Reference

A `.song` file is one `namespace` declaration followed by any number of
definitions, in any order. `//` starts a comment and `///` starts a doc comment,
which is carried through into the generated C++ and Python.

### Primitive Types

| IDL | C++ | Python |
|-----|-----|--------|
| `bool` | `bool` | `bool` |
| `i8` `i16` `i32` `i64` | `i8` `i16` `i32` `i64` | `int` |
| `u8` `u16` `u32` `u64` | `u8` `u16` `u32` `u64` | `int` |
| `f32` `f64` | `f32` `f64` | `float` |
| `string` | `std::string` | `str` |
| `bytes` | `std::vector<std::byte>` | `bytes` |
| `void` | `void` | `None` |

Two modifiers apply to any type, primitive or user-defined:

| Form | C++ | Python |
|------|-----|--------|
| `T[]` | `std::vector<T>` | `list[T]` |
| `T[][]` | `std::vector<std::vector<T>>` | `list[list[T]]` |
| `T?` | `std::optional<T>` | `Optional[T]` |

### Structs

Value types. Fields are encoded in declaration order, with no tags and no
padding on the wire.

```song
struct Quote {
    /// Doc comments land on the generated field.
    string symbol;
    i64 price_cents;
    string[] tags;      // array field
    i64? last_trade;    // optional field
}
```

Each struct gets `encode_<Name>()` and `decode_<Name>()` helpers in the
generated header, plus array variants used when the struct appears as `T[]`.

### Enums and Flags

`enum` generates an `i32`-backed `enum class`; `flags` generates a `u32`-backed
one. Items auto-number from 0, or from the last explicit value plus one. An
enum value may be negative, and two items may share a value (the second is an
alias of the first). The resolver rejects duplicate item names and a value
that does not fit the type (`i32` for an enum, `u32` for flags).

```song
enum Status { idle, running, stopped }              // 0, 1, 2
enum Level { low = 1, high = 10 }                   // explicit values
enum Mode { off = -1, on, normal = 0 }              // negative; normal is an alias of on
flags Permissions { read = 1, write = 2, exec = 4 } // u32-backed
```

Every enum also gets an inline `<Enum>_name()` string helper (see
[Quick Start](#2-generate-code)).

### Services

A stateless RPC interface. Each method is `name(params) -> return_type;`, and
`void` is a valid return type. The `stream` modifier marks a server-push method
(see [Streaming](#streaming)).

```song
service StockTicker {
    get_quote(string symbol) -> Quote;
    get_quotes(string[] symbols) -> Quote[];
    list_symbols() -> string[];
    stream watch(i32 count) -> Quote;
}
```

Generates `kService_<Name>`, a `<Name>Proxy` client, an `I<Name>` interface, and
a `dispatch_<Name>()` server dispatcher.

### Classes

Reference types with remote lifetime. A class holds properties, constructors,
and methods. A member written `TypeName name;` is a property; `readonly` makes
it get-only. A member whose name matches the class is a constructor.

```song
class Counter {
    i32 value;              // read/write property
    readonly i64 created;   // get-only property
    Counter();              // constructors (overloads allowed)
    Counter(i32 start);
    increment() -> void;
    add(i32 delta) -> i32;
}
```

Generates `kType_<Name>`, `kProp_<Name>_<prop>` ids, a `<Name>Proxy` client, and
a `<Name>Base` server class with `prop_get`, `prop_set`, and `dispatch`. Classes
may inherit with `class Derived : Base`, which chains all three to the base.

### Errors

An `error` type declares a payload, and a method may declare which ones it
raises with a `throws` clause listing one or more error types.

```song
error NotFound {
    string key;
}

service Store {
    get(string key) -> string throws NotFound;
}
```

### Accepted but Not Yet Generated

The parser and resolver run ahead of the code generators in a few places. These
forms compile without complaint and are fully validated, but emit nothing:

- **`error` types and `throws` clauses**: validated (a `throws` name must resolve
  to an `error` type) but neither the C++ nor the Python generator emits them.
  Failures currently travel as the wire protocol's error message, not as a
  generated type.
- **Struct inheritance**: `struct S : Base` is checked (the base must be a
  struct, with cycles and field shadowing rejected), but the generated struct
  does not inherit and base fields are not encoded. Class inheritance is
  generated; struct inheritance is not.
- **The `optional` method modifier**: accepted on service and class methods, no
  effect on output. Optional *types* (`T?`) on fields, parameters, and returns
  are generated by all three generators: on the wire, a bool followed by the
  value when it is true.
- **`T[]?`**: generates as `std::vector<T>`. The array modifier wins and the
  optional is dropped rather than nesting.

## Network Distribution

Song supports three communication modes with a unified API:

### Local Services (Pipes)
```cpp
ServiceManager mgr;
mgr.register_service("calc", "./calculator_service", 1);
auto conn = mgr.connect("calc");  // Spawns process, uses pipes
```

### Remote Services (TCP with explicit address)
```cpp
ServiceManager mgr;
mgr.register_remote_service("calc", "192.168.1.50", 12345, 1);
auto conn = mgr.connect("calc");  // TCP connection to host:port
```

### Discoverable Services (TCP with mDNS)
```cpp
ServiceManager mgr;
mgr.register_discoverable_service("calc", "calculator", 1);
auto conn = mgr.connect("calc");  // Discovers via mDNS, then TCP
```

### Running a TCP Service

```cpp
// Service that listens on TCP (explicit port)
int main() {
    ServiceRuntime runtime;
    runtime.register_dispatcher(kService_Calculator, calc_dispatcher);
    runtime.run_tcp(12345);  // Listen on port 12345
}

// Service with mDNS registration (zero-config discovery)
int main() {
    ServiceRuntime runtime;
    runtime.register_dispatcher(kService_Calculator, calc_dispatcher);
    runtime.run_tcp_discoverable(0, "MyCalculator", "calculator");
    // Registers as "_calculator-song._tcp" on local network
    // Port 0 = ephemeral port (OS-assigned)
}
```

## Security

Song provides two security layers: HMAC-SHA256 for message authentication and TLS for full encryption.

### TLS Encryption (Recommended for untrusted networks)

```cpp
// Certificate-based TLS
TlsConfig config("server_cert.pem", "server_key.pem", "ca_cert.pem");
TlsListener listener;
listener.listen(config, 12345);
auto conn = listener.accept();  // Handshake included

// PSK-based TLS (lighter weight, no certificates needed)
TlsConfig psk_config("shared-secret-key", "my-identity", TlsConfig::Mode::psk);
```

### HMAC-SHA256 Authentication (For trusted LANs)

```cpp
// Configure security with a shared key
SecurityConfig security("my-secret-key-32-bytes-long!!!!");

// Client: wrap connection in SecureTransport
auto tcp = std::make_unique<TcpTransport>();
tcp->connect("192.168.1.50", 12345, 5000);
SecureTransport secure(std::move(tcp), std::move(security));

// Server: wrap accepted connection
auto client_tcp = listener.accept();
SecurityConfig srv_security("my-secret-key-32-bytes-long!!!!");
SecureTransport secure_client(std::move(client_tcp), std::move(srv_security));
```

### How It Works

- **TLS**: Full encryption via mbedTLS 4.x. Certificate or PSK mode. `MsgFlags::encrypted` set on all TLS messages.
- **HMAC**: SHA-256 computed over each message, 8-byte truncated tag, constant-time comparison, transparent decorator over any transport.
- Mismatched keys/certs throw `SecurityError`

### HMAC Tag Size

Song uses a truncated 8-byte (64-bit) HMAC tag rather than the full 32-byte SHA-256 output. This is a deliberate tradeoff:

- **Per-message overhead**: 8 bytes vs 32 bytes. At high message rates (100K+ msg/sec in IPC), the 24-byte savings per message is meaningful.
- **Security margin**: 64-bit tags provide 2^64 brute-force resistance, which is sufficient for integrity verification in a same-host or local-network IPC context where the attacker cannot observe enough messages to mount a birthday attack.
- **Complementary to TLS**: Song's HMAC layer provides message authentication (tamper detection), not confidentiality. For cross-network deployment, use Song's built-in TLS transport for encryption with HMAC as defense-in-depth.

This follows NIST SP 800-107 guidance that HMAC truncation to t bits provides t/2 bits of collision resistance, yielding 32-bit collision resistance — acceptable for the threat model (authenticated local/LAN IPC, not internet-facing).

### Registry Authorization

The registry example (`examples/registry`) has **no ownership or authorization model**: any peer that can reach it may register, unregister, re-point, or heartbeat any service name, and clients trust `discover()` results without verification. A peer that re-points a name can redirect another client's RPCs to an endpoint it controls. For that reason the example binds loopback (`127.0.0.1`) by default; `--all-interfaces` is an explicit opt-in for trusted, isolated networks only. A production registry needs a per-name ownership token (issued at registration, required to mutate the name) and a peer-authenticating transport — both intentionally out of scope for the demo.

### Platform Support

| Platform | HMAC | TLS | mDNS |
|----------|------|-----|------|
| macOS    | CommonCrypto | mbedTLS | Bonjour (dns_sd) |
| Linux    | OpenSSL | mbedTLS | Avahi |

## Streaming

Song supports server-push streaming where a method sends multiple incremental results before completion.

### Service Side

```cpp
// Register a streaming dispatcher instead of a regular one
void my_stream_handler(u16 method_id, Buffer& request, StreamWriter& writer) {
    i32 count = decode_i32(request);
    for (i32 i = 0; i < count; ++i) {
        Buffer chunk;
        encode_i32(chunk, i);
        writer.write(chunk);  // Sends MSG_STREAM
    }
    // MSG_STREAM_END sent automatically when writer goes out of scope
}

runtime.register_stream_dispatcher(kServiceId, my_stream_handler);
```

### Client Side

```cpp
Buffer args;
encode_i32(args, 100);
StreamReader reader = conn.call_streaming(service_id, method_id, args);

while (reader.next()) {
    i32 value = decode_i32(reader.chunk());
    // Process each chunk as it arrives
}
// reader.chunk_count() == 100
```

Streaming works over all transports (pipes, TCP, HMAC, TLS).

The example above wires streaming by hand, but you do not have to: a method
marked `stream` in the IDL is code-generated. Codegen emits a `call_streaming`
client proxy (with a typed per-chunk handler), a service interface method that
takes a `StreamWriter&`, and a `dispatch_<Service>_stream` dispatcher, all on a
second service id `kService_<Service>_Stream`. For example,
`stream watch(i32 count) -> Tick;` generates a client `watch(count, on_chunk)`
and a server `virtual void watch(i32 count, StreamWriter& writer)`.

Hand-wired services may put a stream dispatcher and a unary dispatcher on one
service id: the runtime routes each call by the flags passed to
`register_method` (`MethodFlags::streaming` goes to the stream dispatcher). A
method never declared with `register_method` on a shared id goes to the stream
dispatcher.

The Python generator emits the same method as a generator on
`SERVICE_<Service>_STREAM`, yielding one decoded value per chunk as it arrives:

```python
for tick in proxy.watch(10, chunk_timeout=60.0):
    print(tick)
```

`ServiceConnection.call_streaming` is the underlying primitive. An error reply
ends the stream by raising `ServiceError`; abandoning the iterator early closes
the connection, since unread chunks remain on the socket.

## Cross-Subnet Discovery (Registry)

When mDNS can't reach services (different VLANs, cloud environments), use a registry service.

### Running the Registry

```bash
# Start registry on a known host (default port 9999)
./registry_service --port 9999
```

### Client Configuration

```cpp
ServiceManager mgr;

// Configure registry for cross-subnet discovery
mgr.set_registry("registry.example.com", 9999);

// Register a discoverable service (will use registry as fallback)
mgr.register_discoverable_service("calc", "calculator", 1);

// Connect - tries mDNS first, then registry
auto conn = mgr.connect("calc");
```

### Service Registration

Services can register with the registry programmatically:

```cpp
RegistryClient registry("registry.example.com", 9999);

ServiceInfo info;
info.name = "my-calculator";
info.host = "10.0.0.50";
info.port = 12345;

registry.register_service(info);

// Keep alive with periodic heartbeats
while (running) {
    registry.heartbeat("my-calculator");
    sleep(30);
}
```

## Integration Test Suite (Sing)

The `sing/` folder contains complete example projects demonstrating Song's capabilities. Each project includes a `.song` IDL file, generated code, server implementation, and comprehensive integration tests.

See [sing/README.md](sing/README.md) for detailed documentation.

### IPC Tests (Local Pipes)

| Project | Tests | Description |
|---------|-------|-------------|
| [Calculator](sing/ipc/calculator/) | 26 | Basic arithmetic RPC, struct returns, error handling |
| [Stock Ticker](sing/ipc/stockticker/) | 15 | Complex structs, arrays of structs, batch queries |
| [Chat](sing/ipc/chat/) | 23 | Stateful server, message history, pagination |
| [Data Copy](sing/ipc/datacopy/) | 25 | Binary data, chunked file transfer, CRUD operations |

### Network Tests (TCP)

| Project | Tests | Description |
|---------|-------|-------------|
| [TCP Calculator](sing/network/tcp_calculator/) | 9 | Calculator service over TCP sockets |
| [Discovery](sing/network/discovery/) | 4 | mDNS zero-config service discovery |
| [Secure](sing/network/secure/) | 5 | HMAC-SHA256 authenticated communication |
| [Rust Interop](sing/network/rust_interop/) | 9 | C++ client against the Rust service runtime: TCP, HMAC, pipes, streams (skips without cargo) |

### Running Integration Tests

```bash
cd build

# Run all integration tests
ctest -R sing_

# Run individual test suites
./sing/ipc/calculator/sing_ipc_calculator_test
./sing/network/tcp_calculator/sing_network_tcp_calculator_test
```

## Scaffold Sync

One of Song's most practical features: when you modify your `.song` IDL and re-run the scaffold generator, it parses your existing implementation file, diffs it against the current IDL, and appends a structured sync report:

```bash
$ songc --scaffold calculator.song -o output/
# First run: generates calculator_Calculator_impl.cpp with method stubs

# Later, after adding new methods to calculator.song:
$ songc --scaffold calculator.song -o output/
# Appends sync report to existing file:
```

```
// SCAFFOLD SYNC REPORT - calculator.song
// ========================================
// NEW METHODS (add these to your implementation):
//   i64 factorial(i32 n)
//   i64 sum(i32[] values)
//
// REMOVED METHODS (safe to delete):
//   void deprecated_method()
//
// MODIFIED SIGNATURES (update your implementation):
//   divide: return type changed from i32 to DivResult
```

This means you never lose work when evolving your IDL. The compiler tells you exactly what changed and what you need to update.

## Status

All core features are complete and tested:

| Component | Status | Key Details |
|-----------|--------|-------------|
| **Runtime** | Complete | Buffer (4KB SBO), wire protocol v1.1, process management, auto-restart |
| **IDL Compiler** | Complete | Lexer, parser, resolver, C++ codegen, Python codegen, Rust codegen, scaffold sync |
| **Networking** | Complete | TCP transport, mDNS discovery (macOS), registry fallback |
| **TLS Encryption** | Complete | mbedTLS 4.x, certificate and PSK modes, PIMPL design |
| **HMAC Security** | Complete | HMAC-SHA256, constant-time verification, platform crypto |
| **Streaming** | Complete | StreamWriter (service), StreamReader (client), works over all transports |
| **Versioning** | Complete | Semver v1.1, 32-bit capability bitfield, bidirectional init_ack, dynamic extensions |
| **Property Notifications** | Complete | Subscribe/unsubscribe, fan-out via SubscriptionRegistry, multi-client push |
| **Multi-Client** | Complete | `run_tcp_multi()` thread-per-client, shared object registry and subscriptions |
| **Object System** | Complete | Reference-counted remote objects, create/release/property/method dispatch |
| **Logging** | Complete | Handler-based, colored console, source location capture, introspection |
| **Rust Target** | Complete for its scope | `rust/` runtime crate (client and service, TCP and pipes, streaming, HMAC) and `songc --lang rust`; no discovery, TLS, objects or properties |
| **Tests** | 826 C++ total | 663 unit tests + 163 integration tests across 9 projects; plus 84 Rust tests (`cargo test`) and the Python suite |

## Code Quality

- **NO WARNINGS ALLOWED**: Code compiles with `-Wall -Wextra -Werror`
- MIT License headers on all source files (enforced by pre-commit hook)
- Trailing newlines enforced (pre-commit hook)

## Performance

Measured on Apple M4 (macOS, Release build with `-O3 -march=native -flto`):

| Operation | Latency | Notes |
|-----------|---------|-------|
| Buffer encode/decode (i32 + i64 + f64 + string) | 0.012 us | 12 nanoseconds per complete roundtrip |
| Wire header encode/decode | < 0.1 us | 16-byte fixed header |
| Pipe RPC round-trip (call + response) | ~6 us | Full path: serialize → kernel pipe I/O → deserialize → dispatch → return |
| TCP round-trip (localhost) | ~100-200 us | Includes kernel socket overhead |
| Process startup (fork/exec + init handshake) | ~100 ms | One-time cost per service, amortized over all calls |

- **Message overhead**: 16 bytes per message (fixed header)
- **Small buffer optimization**: First 4KB inline (no heap allocation)
- **Zero-copy**: Large buffers can be passed by reference

Pipe RPC latency measured by `test/stress_test.cpp` over 1000 sequential calls to a forked service process.

## Wire Protocol Design Decisions

| Decision | Rationale |
|----------|-----------|
| **Little-endian wire format** | Compile-time enforced via `static_assert(std::endian::native == std::endian::little)`. This is the same choice made by protobuf, FlatBuffers, and Cap'n Proto. Covers x86, ARM (LE mode), RISC-V — effectively all modern targets. Eliminates byte-swapping overhead entirely. |
| **Pipes for local IPC** | Simpler than sockets, faster, debugger-friendly (attach to service process directly) |
| **TCP + mDNS for remote** | Unified API across local/remote, zero-config on LAN, native OS APIs only (no dependencies) |
| **Process isolation** | Crash containment, hot replacement, privilege separation, memory isolation |
| **16-byte fixed headers** | Predictable parsing, `static_assert` on all struct sizes, no variadic headers |
| **8-byte HMAC tags** | NIST SP 800-107 compliant truncation; 24 bytes saved per message at 100K+ msg/sec (see [Security](#hmac-tag-size)) |

## Design Philosophy

Song occupies a specific niche: zero-dependency process-isolated IPC for environments where gRPC's dependency tree is impractical. Embedded Linux, IoT gateways, and resource-constrained systems that need structured RPC but can't afford to pull in protobuf, gRPC, and their transitive dependencies.

The framework is built from scratch — not because reinventing the wheel is the goal, but because the requirements demanded it:

- **Zero external dependencies**: Song compiles with just a C++20 compiler and POSIX. No protobuf, no gRPC, no reflection library.
- **Process isolation as a first-class concept**: gRPC treats transport as a networking concern. Song treats it as a process management concern. Services are fork/exec'd child processes with automatic restart, crash containment, and hot replacement built into the framework.
- **Integrated lifecycle management**: ServiceManager handles spawning, health monitoring, auto-restart with configurable limits, and graceful shutdown. With gRPC, you need separate tooling (systemd, Kubernetes) for this.
- **Hand-written compiler**: The Song compiler is a complete pipeline (lexer → parser → resolver → codegen) that generates C++ and Python from a single IDL, with scaffold sync to track implementation drift. No parser generators, no protoc plugins.

For internet-facing services with broad language support, use gRPC. For same-host or LAN-scoped IPC where you control both endpoints and need minimal footprint, Song delivers the full stack in a single statically-linked library.

## Cross-Language Wire Compatibility

Song's wire protocol is language-independent. The Python client library implements byte-exact compatibility with the C++ runtime:

```python
# Python client talking to a C++ service over TCP
from song.connection import ServiceConnection
from song.generated.calculator import CalculatorProxy

conn = ServiceConnection("localhost", 12345)   # key=b"..." for an HMAC service
conn.connect()
calc = CalculatorProxy(conn)

result = calc.add(5, 3)        # Python encodes → wire → C++ decodes → C++ encodes → wire → Python decodes
div = calc.divide(17, 5)       # Returns DivResult(quotient=3, remainder=2)
```

The Python library (`python/song/`) includes its own Buffer, wire protocol, and connection implementations, not FFI bindings. It covers unary and streaming calls over TCP, with optional HMAC-SHA256 authentication (`key=`) matching the C++ `SecureTransport`; TLS, discovery, objects, and properties are C++ only. All three runtimes (C++, Python, Rust) serialize to the same byte layout, verified by the shared golden vectors and cross-language integration tests.

The Rust runtime (`rust/`) is the third implementation of the same wire
format. All three are checked against one file of byte vectors,
[`test/golden/wire_vectors.txt`](test/golden/wire_vectors.txt), which is
computed by a script that uses none of them (`test/golden/generate.py`), and
against each other over real sockets (see [Rust Target](#rust-target)).

## Rust Target

`rust/` is a Rust crate named `song`: a runtime for clients and services
that is byte-compatible with the C++ runtime and the Python client. It uses
the standard library only, with no third-party crates. `songc --lang rust`
generates the code that goes with it.

### What it supports

| Area | Rust runtime |
|------|--------------|
| Values | Every IDL value type: scalars, `string`, `bytes`, arrays (nested too), optionals, structs, enums, flags |
| Client | `ServiceConnection` over TCP: init handshake with version and capability exchange, unary calls, streaming calls |
| Streaming | `call_streaming` returns an iterator that yields each chunk as it arrives. The per-chunk timeout is an argument of every call (`None` waits without limit); nothing is hardcoded |
| Service | `ServiceRuntime`: unary and stream dispatchers, method registration with flags, capabilities and extension slots, TCP with a thread per client (`run_tcp_multi`, `serve_listener`), pipes on stdin and stdout (`run`) |
| Security | `SecureTransport`: HMAC-SHA256 tags, byte-compatible with the C++ `SecureTransport` and Python's `key=`. SHA-256 and HMAC are implemented in the crate and tested against the FIPS 180-4 examples and the RFC 4231 cases |
| Limits | The same caps as C++: 16 MB per message, string and byte array, 1M array elements. A length prefix is checked against the bytes present before anything is allocated |

### What it does not support

- **mDNS discovery, the registry, TLS, remote objects and properties.** These
  are C++ only. A `class` in the IDL is skipped by the Rust generator, and a
  service method that passes one is refused with an error. A Rust service
  answers an object or property request with an error message.
- **No `ServiceManager`.** A Rust client connects to a TCP address. It does
  not spawn, supervise or restart local services. A Rust service can be
  spawned over pipes by a C++ `ServiceManager`; the reverse is not built.
- **One call at a time per connection.** A call borrows the connection
  mutably; there is no pipelining. This matches the C++ and Python clients.
- **`error` types, `throws`, struct inheritance and the `optional` method
  modifier** generate nothing, as in C++ (see
  [Accepted but Not Yet Generated](#accepted-but-not-yet-generated)).
  `T[]?` generates as a plain `Vec<T>`.
- **A type may not be named** `String`, `Vec`, `Option`, `Some`, `None`,
  `Ok`, `Err`, `Box` or `Self`. The generator refuses the IDL with an error.

### Differences from C++ to know about

- **An enum value that is no item of the enum is a decode error in Rust**
  (and in Python, where it raises `ValueError`). The C++ generator casts any
  integer to the enum. A `flags` type is a `u32` newtype in Rust and accepts
  any bits, as C++ does.
- **A panic in a service method is sent to the client as an error** and the
  service keeps running. (A C++ exception does the same; a C++ crash does
  not.)
- **Byte order is the machine's own in all three runtimes.** None of them
  byte-swaps, so two peers must have the same byte order. Every platform Song
  supports is little-endian, and the shared byte vectors are little-endian.

### Build and test

```bash
cd rust
cargo build                                   # the runtime crate
cargo test                                    # unit, golden vector, client, service, generated code, interop
cargo clippy --all-targets -- -D warnings
```

Rust 1.77 or newer. The interop tests in `cargo test` start the C++
services from `build/` (or `$SONG_BUILD_DIR`), so build the C++ tree first;
a test whose C++ service is not built prints `SKIPPED` and passes.

The CMake build never needs cargo. When `cargo` is on the path, `ctest` also
runs the Rust tests:

| ctest test | What it runs |
|------------|--------------|
| `rust_build` | `cargo build --all-targets` (the other tests wait for it) |
| `rust_cargo_test` | `cargo test`, with a missing C++ service a failure instead of a skip |
| `rust_clippy` | `cargo clippy --all-targets -- -D warnings` |
| `rust_generated_is_current` | The checked-in generator output under `rust/tests/generated/` is what the built `songc` emits |
| `rust_fuzz_smoke` | The fuzz harnesses on deterministic input (`fuzz/rust`) |
| `python_rust_interop` | Python client against the Rust service |
| `RustInteropTest.*`, `RustInteropPipeTest.*` | C++ client against the Rust service |

Without cargo, one test named `rust_tests` reports `Skipped` with a line
saying why, and the C++ tests against the Rust service skip.

### Generate code

```bash
./build/songc --lang rust calculator.song -o src/
# Generates: src/calculator.rs
```

The output is one module per namespace. Put it in a crate that depends on
the runtime (`song = { path = "<song checkout>/rust" }`) and declare it with
`mod calculator;`. It compiles under `#![deny(warnings)]` and passes clippy.
It contains, for each namespace:

| IDL | Rust |
|-----|------|
| `struct S` | `pub struct S` with public fields, `encode_S`, `decode_S` |
| `enum E` | `#[repr(i32)] pub enum E`, `E::from_i32`, `E::name`, `encode_E`, `decode_E` |
| `flags F` | `pub struct F(pub u32)` with one constant per item, `\|`, `&`, `contains` |
| `service Svc` | `SERVICE_Svc` and `METHOD_Svc_<method>` ids, `SvcProxy` (client), `trait Svc` (service), `dispatch_Svc`, `register_Svc` |
| a service with `stream` methods | also `SERVICE_Svc_STREAM` and `dispatch_Svc_stream` |

Ids are numbered exactly as the C++ and Python generators number them:
services from 1, a second id for a service that has stream methods, methods
from 1 within each service. Names keep the IDL's spelling; a name that is a
Rust keyword becomes a raw identifier (`r#type`).

### Client

```rust
mod calculator;

use calculator::CalculatorProxy;
use song::{ConnectOptions, ServiceConnection};

fn main() -> song::Result<()> {
    let mut conn = ServiceConnection::connect("127.0.0.1", 12345)?;
    let mut calc = CalculatorProxy::new(&mut conn);
    println!("{}", calc.add(5, 3)?);            // 8
    let div = calc.divide(17, 5)?;              // DivResult { quotient: 3, remainder: 2 }
    println!("{} r {}", div.quotient, div.remainder);

    // An HMAC service: the same calls over a keyed connection.
    let options = ConnectOptions { key: Some(b"shared secret".to_vec()), ..ConnectOptions::default() };
    let _secure = ServiceConnection::connect_with("127.0.0.1", 12346, options)?;
    Ok(())
}
```

A failed call is an `Err`: `song::Error::Service { code, message }` when the
service answered with an error (the connection stays usable), another
variant when the connection itself failed (it is then closed).

A `stream` method returns an iterator. Each item is one chunk, decoded,
handed over as it arrives:

```rust
use std::time::Duration;

for tick in feed.watch(10, Some(Duration::from_secs(30)))? {
    let tick = tick?;          // an Err here is the service ending the stream with an error
    println!("{}", tick.n);
}
```

Dropping the iterator before the stream ends closes the connection, because
unread chunks are still on the socket.

### Service

```rust
mod calculator;

use std::sync::Arc;

struct Calc;

impl calculator::Calculator for Calc {
    fn add(&self, a: i32, b: i32) -> song::Result<i32> {
        Ok(a + b)
    }
    // ...one method per IDL method. Returning Err sends the client an error.
}

fn main() -> song::Result<()> {
    let mut runtime = song::ServiceRuntime::new();
    calculator::register_Calculator(&mut runtime, Arc::new(Calc));
    Arc::new(runtime).run_tcp_multi(("0.0.0.0", 12345))    // a thread per client
    // or, as a service spawned over pipes:  runtime.run().map(|_| ())
}
```

A `stream` method takes a writer and writes its chunks to it. If it returns
`Err`, the client receives the chunks already written and then the error,
never a clean end of stream:

```rust
fn watch(&self, count: i32, writer: &mut song::TypedStreamWriter<'_, '_, Tick>) -> song::Result<()> {
    for n in 0..count {
        writer.write(&Tick { n })?;
    }
    Ok(())
}
```

For HMAC on the service side, wrap each client's transport:
`runtime.set_transport_wrapper(move |t| Box::new(song::SecureTransport::new(t, key.clone())))`.
`rust/examples/interop_service.rs` is a complete service with both modes.

### How it is tested

- **Byte vectors**: the Rust encoders and decoders against
  `test/golden/wire_vectors.txt`, the file the C++ (`test/golden_test.cpp`)
  and Python (`python/tests/test_golden.py`) tests also read.
- **Scripted peer**: the client against a peer that sends exact frames over a
  real socket (`rust/tests/client.rs`), including a stream that proves chunks
  are delivered one at a time and a chunk timeout that is honored.
- **Cross-language, over TCP**, each direction with unary calls, streams, a
  stream that fails part way, and HMAC on, off and with a wrong key:
  Rust client to C++ service (`rust/tests/interop.rs`), C++ client to Rust
  service (`sing/network/rust_interop/interop_test.cpp`, also over pipes),
  Python client to Rust service (`python/tests/test_rust_interop.py`). Python
  has no service side, so there is no Rust client to Python service test.
- **Generated code**: `rust/tests/generated/` holds `songc --lang rust`
  output for three IDL files, compiled under `#![deny(warnings)]` and run
  client to service (`rust/tests/generated.rs`).

### Fuzzing

`fuzz/rust/` holds libFuzzer harnesses for the Rust decoders, beside the C++
ones. They use no third-party crate (no `cargo fuzz`, no `libfuzzer-sys`):
the crate exports the libFuzzer entry point itself and `fuzz/rust/build.sh`
links clang's libFuzzer runtime. This needs an LLVM clang, as the C++
harnesses do.

```bash
cd fuzz/rust
cargo test                 # the harnesses on deterministic input; no fuzzer needed
./build.sh                 # builds fuzz_rust_wire_decoder and fuzz_rust_buffer_decoder
./fuzz_rust_wire_decoder corpus_wire/ -max_len=256 -runs=1000000
```

The binaries are not built with AddressSanitizer, which needs a nightly
Rust toolchain. The decoders are safe Rust, so what the fuzzer can find is a
panic, an arithmetic overflow or a runaway allocation.

## Platform Support & Limitations

| Feature | macOS | Linux |
|---------|-------|-------|
| Core runtime (pipes, TCP) | Full | Full |
| HMAC-SHA256 security | CommonCrypto | OpenSSL 3.x |
| TLS encryption | mbedTLS | mbedTLS |
| mDNS service discovery | Bonjour (dns_sd) | Avahi |
| Streaming RPC | Full | Full |

**Known limitations:**
- **Size limits** -- One message carries at most 16 MB of payload, and a single string or byte array may be as large as that (the message around it must still fit). A message over the cap fails at the sender with `ProtocolError`. Arrays are capped at 1M elements. Send anything larger as a stream of chunks.
- **TLS requires mbedTLS** -- Optional dependency; builds without it (SONG_HAS_TLS compile flag).
- **mDNS requires platform library** -- Bonjour on macOS (built-in), Avahi on Linux (`libavahi-client-dev`). Both optional; builds without them, discovery tests skip.
- **Property push shares the call connection** -- `SubscriptionRegistry` fans `MSG_PROP_NOTIFY` out to subscribed transports over pipes (`run()`) and TCP. Calls and subscriptions may share one connection: the client demuxes interleaved notifications from call replies. `poll_notifications(timeout)` throws `ServiceError` when nothing arrives within the timeout.
- **Remote objects are creator-scoped, not durably shared** -- The object registry is shared across TCP clients, so a client that already knows an object id can call it. But an object is reference-counted to its *creating* connection and deleted when that connection drops, even if another client still holds the id: there is no reliable handoff, and a client that disconnects and reconnects cannot re-acquire the object it made. Object ids also carry no ownership check, so any client can read, mutate, or release any object by id. Treat a remote object as a view owned by one client for the life of its connection, not a durable shared registry. A refcount-scoped lifetime (survive while any client references it) plus per-object ownership is a known future improvement, not yet done.

## References

- Wire protocol specification: [`include/song/wire.hpp`](include/song/wire.hpp)
- IDL grammar: [`compiler/parser.cpp`](compiler/parser.cpp)
- Integration test suite: [`sing/README.md`](sing/README.md)
- Python client library: [`python/`](python/)
- Rust runtime crate: [`rust/`](rust/)
- Byte vectors shared by the C++, Python and Rust tests: [`test/golden/wire_vectors.txt`](test/golden/wire_vectors.txt)

## License

MIT License - Copyright (c) 2026 dbjwhs
