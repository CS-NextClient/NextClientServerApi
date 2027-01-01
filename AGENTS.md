# NextClientServerApi

This repository builds a 32-bit AMX Mod X module for Counter-Strike 1.6. Production services synchronize explicit entity fields to NextClient recipients. Read the affected service, native, and client consumer before changing their shared protocol.

## Build and verification

CMake 3.16+, C++17, and a 32-bit compiler toolchain are required. On Windows, initialize the MSVC x86 environment with `vcvarsall.bat x86` before using Ninja. Configure a build directory before building; the local `cmake-build-release-visual-studio-2026-x86` directory uses Ninja, MSVC x86, Release, and enabled tests.

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DNEXTCLIENTAPI_BUILD_TESTS=ON
cmake --build build --target material-visibility-tests --parallel
cmake --build build --target entity-sync-packets-tests --parallel
cmake --build build --target material-entity-sync-tests --parallel
ctest --test-dir build --output-on-failure
cmake --build build --target nextclientapi_amxx --parallel
```

Build one target per command. Use BelowNormal priority for Windows builds and tests; all CPUs are permitted. Select focused CTest scenarios while implementing a localized change, then run the affected suite once. Keep passing evidence for the same source, dependency, and build configuration snapshot. Generated SDK configuration headers may change during configure; preserve unrelated working changes in those files.

`material-entity-sync-tests` compiles the production native, string registry, entity synchronization, material service, and serializer with external engine and transport fakes. The transport retains message type and recipient identity. Test complete reconstructed state separately for each recipient, including registration order, first frame, late join, visibility changes, disconnect, version, and readiness. Material bindings are ordered complete `(preset_id, material_id)` pairs; several materials may use one preset.

Compile the maintained test plugin with the real AMX Mod X compiler and the AMX Mod X/ReAPI include directories. Configure the optional `pawn-material-plugin` CTest with `-DNEXTCLIENTAPI_PAWN_COMPILER=<AMXXPC_PATH>` and `-DNEXTCLIENTAPI_PAWN_INCLUDE_DIR=<AMXX_REAPI_INCLUDE_DIR>`; compiler warnings fail this test. The repository's API include must be supplied explicitly for a direct invocation:

```powershell
amxxpc amxx_test/addons/amxmodx/scripting/test_nextclient_api.sma -iaddons/amxmodx/scripting/include -i<AMXX_REAPI_INCLUDE_DIR> -o<OUTPUT_DIR>/test_nextclient_api.amxx
```

Do not launch a game or live server for automated verification. Do not install or copy build outputs into a running server as a verification step.

## Native and wire contracts

Pawn material parameters use `Float:` cells. A native reads the cell's IEEE 754 bits through `amx::CellToFloat`; passing an integer cell does not perform numeric conversion. Read floating-point command arguments with `read_argv_float` and pass finite values in the material parameter's declared units. The wear command uses `0.0` for untouched and `1.0` for fully worn.

The wire schema is explicit in `include/nextclientapi_amxx/ncl_entity` and the corresponding service descriptor and serializer. C++ object layouts, variants, pointers, and bookkeeping fields are process-local and must never be sent as raw structs. Keep client and server type IDs, field order, field masks, sizes, and little-endian encoding consistent. Create headers contain a one-byte type and two-byte sync ID; update headers add a two-byte field mask. Material fields are the rendered entity's uint32 index, ordered string-ID pairs, then string-ID/float parameter pairs. Collection chunks and clear/removal operations must reconstruct the complete state.

`msg_ex::kMaxPayload` is 192 bytes. A string registration uses a two-byte ID and a null terminator, so a registered string or complete scoped parameter key can contain at most 189 bytes. Validate all names and finite values before state mutation. Send reliable string registrations to each recipient before any packet references those IDs; one recipient's known-string state cannot authorize another recipient's references.

A material synchronization owner is identified by sync ID, entity type, edict pointer, and edict serial number. Check the complete identity with `EntitySync::IsBoundTo` before mutation, destruction, or visibility changes. Numeric IDs can be recycled and do not establish ownership by themselves.

Generic `EntitySync` delivery requires a known client version and the first frame. Version 2.5.0 or later enables all entity types. Earlier versions that explicitly report `materials_v1` receive only material entities. Withdrawing that report removes those entities for earlier versions. Generic delivery does not use `IsClientReady` as a separate gate. Clients without a handler for the material type ignore that type. `MaterialEntitySync` owns the separate through-wall packing policy: the recipient must be ready and support materials V1, and the current source, drawn entity, and packing host identities must remain valid. Test these policies separately rather than applying the packing gate to generic packet delivery.

## Code review

Read the applicable directory rules and establish the comparison base before editing or reviewing. For a single commit use its parent. For an inclusive range use the parent of the first commit and the last commit. For a branch include all feature commits and exclude changes brought in from upstream. Keep these endpoints through the final review. Trace affected callers, state owners, and consumers outside the diff. Historical sessions can explain a constraint. Verify that the constraint applies to the checkout under review.

Cover the areas affected by the change.

- **Lifetime and ordering.** Check AMX Mod X attach, plugin loading, server activation and map changes, client disconnect and slot reuse, and module detach. Trace hook and signal registration, cleanup, callback ordering, and any references that can outlive a player or entity.
- **ABI and public contracts.** Check 32-bit layouts, pointer depth, calling conventions, callback signatures, and return values at AMX Mod X, Metamod, ReHLDS, and ReGameDLL boundaries. For Pawn natives and forwards, trace the public `.inc` declaration, native registration, argument decoding, and plugin callers.
- **Message delivery.** Trace the server producer, serialization, transport, and NextClient handler. Check the actual recipients, reliability, send order, capability gates, and stock message behavior. For entity synchronization, check the reconstructed state for each affected recipient across first frame, late join, visibility changes, reconnect, and removal. Apply [Native and wire contracts](#native-and-wire-contracts) where they govern the change.
- **Ownership and reuse.** Identify the owner of mutable state. Check for an existing helper in the STL, the server SDK, or project utilities before adding one. Keep shared policy with its owner and use names that describe what an API does.
- **Project conventions.** Check naming, API shape, dependencies, comments, and formatting against the root and local rules. Use the [required style audit](#required-style-audit) for C++ changes. Keep style changes within the affected code.
- **Verification.** Use a current CMake configuration and verify the affected targets and consumers. For a reported defect, use a test that exercises the failure scenario where practical. Distinguish build, test, installation, and runtime evidence.

After applying review fixes, check the final diff against the original base in a separate pass. For a convention violation, cite the affected line and rule. For each new helper or class, check existing implementations and identify the behavior that requires separate code.

A behavioral finding identifies the trigger, incorrect result, and precise code location. Support it with the actual call path or a reproducing test. Report a candidate as a confirmed defect only when its preconditions can occur. State any open questions, the checks performed, and the relevant coverage limits.

### Required style audit

Review every file in the comparison. Read new files in full and limit comments on existing files to the changed code and its effects. Check deletions and files outside the C++ audit separately, including Pawn includes and plugins, configuration, materials, build scripts and documentation.

Run the following commands at the repository root in a Python 3.10 or later virtual environment. Set `BASE` to the comparison commit from [Code review](#code-review). To review committed changes replace `--worktree` with `--head HEAD` in both runs. For a historical revision without [rules.json](tools/style_audit/rules.json), use `--head REV --rules-from-worktree` in both runs. This selects the local rule file explicitly while keeping the sources, directory instructions and formatter settings from `REV`.

```sh
python -m pip install -r tools/style_audit/requirements.txt
python tools/style_audit/audit.py --base "$BASE" --worktree
python tools/style_audit/audit.py --base "$BASE" --worktree --require-review
```

The rule file defines file extensions, member group order, the manual checklist, descriptions and severity levels. Naming patterns match the complete identifier. A `required_pattern` flags a mismatch and a `flag_pattern` flags a match. Keep these settings consistent with [Conventions](#conventions). Run `python -m unittest discover -s tools/style_audit` after changing the tool or its rules.

Between runs, use `build/style-audit/report.json` to locate changed ranges, applicable instructions and findings. Review each file in `queue.jsonl`, including those without findings. Check parser gaps manually and assess formatter suggestions against the layout rules. Preserve ABI and line endings. Append each reviewed file's queue entry to `reviews.jsonl` in the same directory with an individual `note` describing the checks, findings, fixes and justified exceptions. Do not blanket-approve the queue.

Rerun the audit after edits. Changing a file invalidates its review key. Changing the rules invalidates all keys. Verify the file count and the `--require-review` result. Report both comparison commits, outstanding findings, exceptions and any checks that could not run. A passing audit verifies the automated rules and the presence of review records. Review the content of each note separately.

## Conventions

Keep directory-specific instructions in an `AGENTS.md` beside the affected code. Use local instructions to supplement the root rules.

**Documentation.** Keep maintained guides, references, and test procedures under [`docs/`](docs/). Write the English originals in American English and link each translation to its counterpart in a matching `.ru.md` file. Keep [`README.md`](README.md) as the project entry point. Keep each prose paragraph on one source line and preserve structural line breaks in lists, tables, code, and diagrams.

Give each maintained document a clear reader task. Architecture guides describe actual modules and their interactions. Workflow guides explain prerequisites, steps, outputs, and interpretation. References define public APIs, formats, and observable behavior. Test procedures define actions and acceptance criteria. Keep implementation details and source-editing rules in the applicable `AGENTS.md`. Link to the document that owns a contract. When moving a topic, update both language versions, inbound links, and section anchors. Use Mermaid when it clarifies module interactions or data flow. Keep labels and structure in sync across translations.

Write Russian translations in natural technical prose with short sentences and concrete verbs. Use established terms consistently and explain unfamiliar terms on first use. Preserve commands, identifiers, numeric limits, and conditions.

**Naming.** Use `CamelCase` for C++ methods and functions, `Module_Function` for public global feature functions, and the subsystem's naming within its namespace. Use `g_CamelCase` for globals, `kCamelCase` for `constexpr` constants with acronyms written as words, `snake_case` for locals, and `CamelCase` names ending in `Func` for function pointer aliases declared with `using` or `typedef`. Use the `_t` suffix for other typedefs and `CamelCase` for other callback aliases declared with `using`. Simple accessors use `get_x()`, `is_x()`, `are_x()`, or `should_x()`. Use `is_x()` only for a direct read or a simple expression. Use `IsX()` for more complex predicates over known state. Operations that change state use `CamelCase`, such as `SetX()` and `RemoveX()`. Preserve external API names and published Pawn native and forward names.

**User messages.** Use the standard `ncl_` prefix for new NextClient user messages, such as `ncl_radar_v1` and `ncl_armor_v1`. The server registration and client hook must use the same case-sensitive name.

**File names.** Use `CamelCase` for C++ files organized around a primary class, struct, or enum. Keep related types together when one is the main type. Use `snake_case` for C++ files that expose free functions.

**Predicates.** Use `Is` for an answer read from known state, `Check` when answering performs work, and `Ensure` when the operation establishes a condition and reports success. Third-person verbs such as `Contains` or `Blocks` already express a predicate. Use a name that signals any loading or computation an accessor performs.

**Comments.** Write concise comments in American English. Explain ordering requirements, workarounds, invariants that span modules, and external API behavior where the code alone cannot express them. Document a function's own guarantees or correctness requirements. Keep each fact in one place. Use the commit message to explain the purpose of the change.

**Declarations.** Use `#pragma once`. Use empty braces for zero-valued member defaults and `=` for nonzero or named member defaults. Use `=` for local initialization. Leave variables unqualified unless `const` enforces a required invariant. Use pointers and references to `const` for read-only data, and qualify read-only member functions with `const`. Prefer explicit types, including for resets with empty braces, and reserve `auto` for iterators and verbose types. Reserve C-style casts for numeric conversions. Use `reinterpret_cast` for pointer reinterpretation and `memcpy` for copying object representations when appropriate. Brace control-flow blocks. Place file-scope constants in an anonymous namespace. Include the corresponding header first, then standard library, external, and project headers. Use just the file name for headers in the same directory and module. Resolve other project headers from the configured include roots, such as `src/` and `include/`. Avoid parent-relative includes.

**Function definitions.** Prefer defining functions declared in headers in their corresponding `.cpp` files. Keep definitions available in headers when callers need them for template instantiation or constant evaluation.

**Code layout.** Place type declarations and definitions before function definitions at file or namespace scope, including anonymous namespaces. Separate setup, control flow, result handling, and returns with blank lines when they form distinct blocks. Use multiple lines for nonempty function bodies and control-flow blocks. Wrap calls, signatures, and aggregate initializers by argument or element when this improves readability. Follow the root [`.clang-format`](.clang-format) for indentation and braces.

**GoogleTest assertions.** Store raw string literals containing backslashes in a local variable before passing them to a GoogleTest assertion. The traditional MSVC preprocessor can misinterpret backslashes when the macro stringifies its arguments.

**Class member order.** Use this order and omit empty groups.

1. Public nested types.
2. Private nested types.
3. Private nonstatic variables.
4. Private static variables.
5. Public variables, including static variables.
6. Public nonstatic methods, including constructors and destructors.
7. Private nonstatic methods.
8. Private static methods.
9. Public static methods.

Repeat access labels as needed. Place a static constant used by a member type, such as an array bound, before its first use and explain the exception with a short comment. When reorganizing a class, preserve the relative order of nonstatic fields and virtual methods to preserve object layout, construction order, and the virtual interface.

**API shape.** Group related types, functions, and constants in subsystem namespaces. Keep mutable state with the class that owns and resets it. Group related classes in one header when they have a common owner. Within a subsystem namespace, use function names without a redundant subsystem prefix. Keep Pawn declarations in [`addons/amxmodx/scripting/include/`](addons/amxmodx/scripting/include/) consistent with native registration and implementation. When changing a network message, verify compatibility with the NextClient versions that can receive it and follow [Native and wire contracts](#native-and-wire-contracts).

**Changes.** Keep changes focused and format only touched lines. Prefer a deterministic fix when the code establishes the cause. Treat an impossible internal state as an invariant violation. Add production behavior only when a reproducing test proves the need.

## Traps

- Preserve each edited file's existing line endings and encoding. Whole-file normalization makes unrelated changes harder to review.
- Use the existing SDK declarations and access layers under [`deps/goldsrc/`](deps/goldsrc/) for engine and game DLL types, functions, and hooks. Keep ABI declarations at the SDK boundary.
- The module's source list in [`CMakeLists.txt`](CMakeLists.txt) is explicit. Add each new module `.cpp` to the target and add it to affected test targets that compile the production code directly.
- CMake generates [`amxx/config.h`](deps/goldsrc/amxmodx/include/amxx/config.h) and [`metamod/config.h`](deps/goldsrc/metamod/include/metamod/config.h) in the source tree. Make intentional configuration changes in the CMake settings or the corresponding `config.h.in` templates and check generated file diffs after configure.
- The default build includes `INSTALL_ALL` through `BUILD_AND_INSTALL_ALL`. That target copies the module when `nextclientapi_amxx_COPY_TO_PATH` is set. Build the explicit `nextclientapi_amxx` target for verification without installation.
