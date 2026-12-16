# MCP Prompts — recipe-catalog projection (track 02, WP B)

The MCP server (`src/agent/mcp_server.{h,cpp}`) exposes the harness recipe
catalog (`src/agent/harness/recipe_catalog.*`, recipes in
`data/agent/recipes/*.json`) through the MCP **prompts** surface. Before
this track, `prompts/list` returned an empty array and `prompts/get` did not
exist.

## Design rules

- **Read-only projection.** The prompt surface never instantiates plans and
  never resolves dataset references. It reads the loaded `RecipeCatalog`
  (lazy-loading via the catalog's own default-directory path when the
  process has not initialized the harness) and renders bounded text.
  Resolution stays at execution time (`instantiateRecipe`), so the
  projection carries no initialization order of its own.
- **Prompt name contract:** `recipe/<recipe_id>` — always the recipe id, no
  other prefixes. A name without the prefix is a typed `-32602` refusal.
- **Arguments come from the recipe's declared `slots[]`** (each becomes
  `{name, description, required}`). There are no other parameter surfaces.

## prompts/list

Bounded page + honest totals, same pagination protocol as `tools/list`
(numeric cursor; a non-numeric cursor is a typed `-32602` refusal):

```jsonc
// request
{ "method": "prompts/list", "params": { "limit": 5, "cursor": 0 } }
// response (one page)
{ "prompts": [ { "name": "recipe/<id>", "title": "...", "description": "...",
                 "arguments": [ { "name": "<slot>", "description": "...",
                                  "required": true } ] } ],
  "count": 5, "total": 101, "cursor": 0, "nextCursor": 5 }
```

Budgets: one page ≤ **100** descriptors (`limit` clamps into `[1, 100]`;
default 50). Descriptors are sorted by name, so the numeric cursor is stable.

## prompts/get

Validates, then renders a bounded, path-safe prompt message:

- unknown prompt name, unknown argument key, missing required slot →
  JSON-RPC `-32602` (the harness's stable error code rides the message).
- the rendered text is a structured projection (recipe id, title,
  description/intent, modality, the argument list with caller-supplied
  values echoed **verbatim**, the declared steps with their `operator_id`s,
  outputs, verification note). The render **cannot contain a resolved
  absolute path** — it never resolves anything — and the shared credential
  redaction pass (`tool_catalog::redaction::redact`) runs before the bytes
  leave the process.
- one rendered message ≤ **64 KiB** (`-32000` with a `PROMPT_TOO_LARGE`
  code when exceeded).
- shape: `{ "description", "messages": [ { "role": "user",
  "content": { "type": "text", "text": "..." } } ] }`.

```jsonc
// request
{ "method": "prompts/get",
  "params": { "name": "recipe/harness.temporal_ndvi_phenology",
              "arguments": { "input_scene": "scene_a.tif" } } }
```

## Capability advertisement

`initialize` advertises `prompts: { listChanged: false }` alongside `tools`.

## Pi bridge mapping

The Pi extension (`pi/exp-rs-spatial.ts`) surfaces the same surface as two
bridged tools, `exprs_list_prompts` and `exprs_get_prompt`, following the
existing bridge-tool conventions (see `pi/test/prompts_bridge.test.mjs`).

## Where the code lives

| Piece | File |
| --- | --- |
| projection APIs (`promptSummaries`, `promptDocument`) | `src/agent/harness/recipe_catalog.{h,cpp}` |
| MCP branches + budgets | `src/agent/mcp_server.cpp` (`kMaxPromptsPerPage`, `kMaxPromptRenderBytes`) |
| handler declarations | `src/agent/mcp_server.h` |
| C++ suite | `tests/agent/test_mcp_prompts.cpp` |
| bridge suite | `pi/test/prompts_bridge.test.mjs` |
