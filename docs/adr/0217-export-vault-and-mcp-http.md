# ADR 0217 — Export vault (sicnu.export-vault/1) and MCP Streamable HTTP (loopback)

- Status: accepted (2026-12-25)
- Track: outputs-encryption-and-mcp-http-202612 (GOAL 04 · WP A–D)
- Supersedes: none; extends ADR 0211 (CLI exit contract), the outputs
  manifest chain (`sicnu.output-manifest/1`, outputs-management phases 1–4),
  and the MCP transport story of ADR 0022 (stdio) / phase-3 WP B (session
  keys). Closes the two items every outputs phase since phase 1 recorded as
  后续 (导出加密 / MCP 多会话与网络传输).

## Context

Exports (`asset:export`, zip/split, STAC publish) are plaintext; users with
location-sensitive outputs had to step outside the manifest chain to hand a
password-protected archive to email or a file host. MCP had exactly one
transport — stdio — so one Pi session owned one process and no second client
could share the same execution authority. Both gaps were re-confirmed on
`origin/master` (`8de0c23f4`): zero encryption primitives in the export
chain, zero HTTP transport in `src/agent`.

The build-side facts that shaped this decision: Qt (6.8+, host 6.12.1)
ships PBKDF2, HMAC and SHA-256 but **no block cipher and no AEAD**;
OpenSSL is not in the project's build closure (Qt links it internally;
vcpkg.json has no openssl entry); QCA is closed off inside the vendored
qgis_core auth path.

## Decision

1. **Container format `sicnu.export-vault/1`, standard primitives only.**
   PBKDF2-HMAC-SHA256 (RFC 8018, 600,000 rounds default, header-declared),
   key separation `encKey‖macKey` from one 64-byte master (TLS key_block
   shape), HMAC-SHA256 authentication (RFC 2104) with domain-separated
   header/file MACs, AES-256-CTR (NIST SP 800-38A) per file with a random
   nonce as IV, composed Encrypt-then-MAC: nothing is ever decrypted before
   authentication passes. The plaintext header carries name/size/sha256 per
   entry (listing without the password; header stays free of any
   crypto-output fields — per-file MACs live in the container body so the
   header length cannot depend on ciphertext). Streaming everywhere
   (64 KiB chunks, 8 GiB per-file ceiling, memory flat in file size). No
   home-grown primitive at any layer.
2. **Pluggable cipher backend; default = system tool, typed refusal
   otherwise.** Qt cannot supply confidentiality, and adding an in-process
   audited crypto library is a new build dependency that needs a human
   decision (vcpkg entry, Windows story). The `OutputCryptoBackend` seam
   therefore ships with one production backend, `openssl-enc-aes-256-ctr`,
   which drives the system `openssl enc` tool: key material travels in an
   environment variable (never argv, never disk), the nonce rides the
   explicit `-iv`, and a missing tool yields typed `BACKEND_UNAVAILABLE`
   (exit 5) — never a homemade cipher. Swapping in an in-process backend
   later changes no format and no released vault.
3. **Manifest chain reconnect.** `ExportArchive::unpackDirectory` runs
   `verifyExportedTree` over the restored `manifest.json`, so a vault is a
   transport envelope around the existing size+sha256 chain, not a
   replacement: vault-level failures exit 3 (typed AUTH_FAILED et al.),
   a failing restored manifest exits 2 (the source was already
   inconsistent when packed).
4. **Password discipline.** No password material in argv/logs/disk; CLI
   reads `SICNU_EXPORT_VAULT_PASSWORD` or an echo-off prompt; the dialog
   keeps fields only for its lifetime. Derived keys wipe through
   `SecureBytes` (best-effort; documented QString residual).
5. **MCP Streamable HTTP is a loopback transport in front of the existing
   server, not a new server.** `McpHttpBridge` (`src/agent/`) owns a
   `McpServer` subclass that overrides the protected-virtual `send*`
   emitters (the transport seam the header declares) and feeds parsed
   requests to `handleRequest` — `mcp_server.{h,cpp}` stay untouched.
   POST = one JSON-RPC message (`application/json` response; 202 for
   notifications/responses), GET = the single server→client SSE channel,
   DELETE ends the session. Session id from OS entropy, required after
   initialize (400 missing / 404 unknown), `Mcp-Session-Id` rebinds the
   phase-3 resources session key (drop-before-rebind, R2-11). Origin
   validation per the spec's DNS-rebinding MUST; body cap 8 MiB (413);
   header cap 16 KiB (431); SSE idle closes at 90 s; **non-loopback
   binding is refused in the API itself** — no option exists to listen
   elsewhere. Loopback capacity is bounded by design: 16 concurrent
   connections (503 past that), a 4 MiB server-side SSE backlog (a client
   that stops reading is dropped and may resubscribe), and a crashed
   client cannot wedge the server — a header-less initialize replaces an
   orphaned session. Authentication and multi-client sessioning remain out
   of scope on purpose (single-user loopback posture).
6. **Exit-code mapping** stays inside ADR 0211's published table: usage/
   structural → 6, wrong password/tamper/io → 3, backend missing → 5,
   restored-manifest failure → 2, success → 0.

## Consequences

- Exports become deliverable through untrusted channels with the manifest
  chain intact; the CLI gains `outputs pack|unpack` (dispatch wiring lands
  after open PR #2863 merges; a macro-gated shim exercises the identical
  command code until then), and the Dock gains 「窗口 → 加密导出包…」.
- A second MCP transport exists for hosts that cannot use stdio; wiring
  `--mcp-http <port>` into `main.cpp` is a follow-up (main.cpp is owned by
  open PR #2870), as is the Pi bridge HTTP client (next track).
- Security posture is honest about residual limits: argv/env of the openssl
  child is same-user readable; QString password copies are not zeroizable;
  notifications emitted with no open SSE stream are dropped (stdio has the
  same shape). Introducing an in-process audited crypto library remains an
  open human decision recorded in the track's DECISIONS.md (D-1).
