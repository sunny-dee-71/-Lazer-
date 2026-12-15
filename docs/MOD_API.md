# Native mod host API

Native mods export `lazer_mod_init_v2` and receive a `LazerHostApiV2`. The
guest-memory callbacks are appended to that structure without changing API
version 2; check `struct_size` before using them so the same mod can detect an
older host.

The callbacks provide:

- `read_bytes` and `write_bytes` for validated guest virtual-address ranges.
  Writes can temporarily grant guest page write permission and restore the
  original permission afterward. Both operations are synchronous on the
  guest's main thread.
- `pattern_scan` for byte patterns with whitespace-separated hexadecimal bytes
  and `?`/`??` wildcards. It returns the first matching guest address, or zero
  when the pattern is invalid, unreadable, or not found.
- `get_module_base` and `get_module_size` for loaded ELF libraries, matched by
  soname or loaded path's filename. Both return zero if no image matches.
- `alloc_guest_memory` and `free_guest_memory` for per-mod read/write guest
  allocations. Allocation returns zero on failure; a mod can free only blocks
  it allocated through this API.
- `call_guest_function` for synchronously calling a returning ARM64 guest
  function on the guest main thread. It accepts up to eight 64-bit arguments,
  passes them in X0–X7, and writes the X0 return value to the output pointer.
  It returns an error when the guest is not ARM64, the target is not executable,
  the call cannot be scheduled, or the argument list is invalid.

Integer-returning callbacks use zero for success. For `read_bytes`,
`write_bytes`, `free_guest_memory`, and `call_guest_function`, nonzero results
are 1 for invalid arguments, 2 for an operation failure, and 3 for a reported
runtime exception.
These callbacks expose generic emulator primitives; mods remain responsible for
game-specific structures, offsets, and calling conventions beyond the basic
ARM64 integer-register ABI.
