# Lazer integration

Lazer-owned feature implementations live under this directory, grouped by the
Venture subsystem they extend (`common`, `launcher`, or `runtime`). Keep new
feature-specific implementations here rather than copying or replacing
Venture-owned source files. Shared integration points may still need small
hooks where a feature uses Venture lifecycle or data.

`cmake.cmake` is the integration boundary: it contributes Lazer sources to
Venture's existing component targets without creating reverse target
dependencies. Headers left at their former `src/common`, `src/launcher`, and
`src/runtime` paths are forwarding interfaces for existing Venture call sites.
When changing an integration point, keep the Venture-side change to the small
forwarding include or feature hook and put the implementation in `src/lazer`.
