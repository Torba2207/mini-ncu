# mini-ncu

A simulator of the network control unit (NCU) of an optical network node. Tasks are listed in `tasks.md`.

## Building the backend

Requirements: CMake ≥ 3.20, a C++23 compiler (GCC 13+ or Clang 19+, `<expected>` and `<format>` are required), and Ninja (optional).

Run all commands from the repository root. Sources live in `backend/`, build output goes to `build/` (ignored by git).

### 1. Configure

```sh
cmake -S backend -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DNCU_SANITIZE=ON
```

- `-S` — directory containing `CMakeLists.txt`; `-B` — build directory.
- `-G Ninja` — generator; without it CMake uses Makefiles.
- `-DCMAKE_BUILD_TYPE=Debug` — build type: `Debug`, `Release`, `RelWithDebInfo`.
- `-DNCU_SANITIZE=ON` — enable AddressSanitizer and UBSan (only affects `Debug` builds).
- `-DNCU_TSAN=ON` — enable ThreadSanitizer (only affects `Debug` builds). It cannot be combined with `NCU_SANITIZE`, so use a separate build directory, see below.

You only need to reconfigure when changing options. Edits to `CMakeLists.txt` are usually picked up automatically on the next build.

### 2. Build

```sh
cmake --build build
```

### 3. Run

```sh
./build/mini-ncu        # REST API on port 8080
./build/mini-ncu 9000   # another port
```

The simulator prints telemetry ticks and alarms until you press Ctrl+C. The REST API listens on `127.0.0.1` only.

### 4. Test

```sh
ctest --test-dir build --output-on-failure
```

The first configure downloads cpp-httplib, nlohmann/json and GoogleTest, so it needs internet access. Use `-DNCU_BUILD_TESTS=OFF` to skip the tests and GoogleTest.

### Useful commands

```sh
# Clean rebuild
cmake --build build --clean-first

# Separate release build without sanitizers, next to the debug one
cmake -S backend -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release -DNCU_SANITIZE=OFF
cmake --build build-release

# Separate build with ThreadSanitizer
cmake -S backend -B build-tsan -G Ninja -DCMAKE_BUILD_TYPE=Debug -DNCU_TSAN=ON
cmake --build build-tsan

# Show current build options
cmake -L -N build | grep -E 'CMAKE_BUILD_TYPE|NCU_'

# Start from scratch (stale CMake cache or generator change)
rm -rf build
```

## REST API

Start the server first: `./build/mini-ncu`.

```sh
API=http://127.0.0.1:8080/api/v1

# Whole shelf: 8 slots, null for empty ones
curl $API/shelf

# Card in a slot. 400: bad slot number, 404: empty slot
curl $API/cards/1

# Port by name. 404: no such port
curl $API/ports/1-1-N1

# Enable or disable a port. 400: bad JSON or value, 404: no such port
curl -X PATCH $API/ports/1-1-N1 -d '{"adminState":"down"}'

# Alarms. Both filters are optional: severity is minor, major or critical; active is true or false
curl "$API/alarms"
curl "$API/alarms?severity=major&active=true"

# Insert a card (transponder or amplifier). 201 with a Location header, 400: unknown type, 409: occupied slot
curl -i -X POST $API/slots/5/card -d '{"type":"transponder"}'

# Remove a card. 204, 404: empty slot
curl -i -X DELETE $API/slots/5

# Number of connected event streams
curl $API/stats

# Live events (Server-Sent Events), runs until Ctrl+C. 503: more than 32 streams
curl -N $API/events
```

Event types: `alarm-raised`, `alarm-cleared`, `telemetry`, `card-inserted`, `card-removed`. A `: ping` comment is sent every 15 seconds. A client that reads too slowly is disconnected: it should reconnect and read `/shelf` and `/alarms` again.

The alarm list contains all active alarms and the last 200 cleared ones.

Every error has the same format:

```json
{"error": "not_found", "detail": "slot 5 is empty"}
```
