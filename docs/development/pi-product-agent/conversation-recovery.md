# Product conversation recovery

Pi history belongs to one conversation in one saved project. The project binding
uses the canonical project filename; an unsaved project has only a dock-lifetime
identity. Moving the project creates a different binding. The native backend
retains its existing behavior during migration.

After a successful round, both the SDK and the current native tool host must be
idle before a checkpoint can be requested. The Node wrapper validates the locked
SDK format, branches, compaction and complete tool call/result pairs. Qt stores
the bounded checkpoint and its final JSON SHA-256 through the existing atomic
sidecar writer in `QStandardPaths::AppDataLocation/pi-conversations`. Settings
contain only the conversation ID. Model profiles and credentials keep using the
existing configuration and secret store. The current API credential is scrubbed
before capture is delivered; this does not promise to redact arbitrary secrets
that a user deliberately places in conversation text.

Every non-empty API credential is scrubbed, including short credentials and
JSON-escaped echoes. Length does not distinguish a local placeholder from a
real secret. If a credential such as `1` overlaps a checkpoint identity, hash
or object key, saving fails with `CHECKPOINT_REDACTION_FAILED` instead of
changing that structure or persisting the credential. The completed run and
an earlier saved checkpoint remain governed by the normal failure contract.

The native transport also refuses a credential collision with a protocol
identity, locked version or receipt hash as `protocol_identity_redaction`
before delivering that event. It never rewrites those structural facts.
Consequently a key such as `1` that occurs in fixed protocol metadata can
refuse the session itself, rather than only its checkpoint.

The product host selects tools with language-stable contracts. QGIS
`ProviderAlgorithmAdapter` tools use translated descriptions and enum values,
so they are excluded from this bounded product-agent surface; they remain
available in the Processing toolbox and standalone MCP catalog. Python, core
native operators, spatial inspection, discovery and view tools retain their
complete schemas and strict revision checks. Switching UI language therefore
does not require weakening enum or checkpoint validation. Checkpoints created
with an earlier, different tool selection fail the existing binding check;
start a new conversation rather than rewriting their saved revision.

The checkpoint limit is 1 MiB. Saving has a ten-second protocol deadline and
blocks the next prompt until its result is known. Overflow, unsupported state or
a binding mismatch fails explicitly rather than truncating history. An earlier
checkpoint is kept on failures before publication. If publication succeeded but
verification failed, the UI reports that uncertainty without promising an old
version remains available.

Choose **Restore conversation** to initialize history. Restoration never sends
a model prompt, restores an approval or replays a task. A new explicit prompt
continues the same SDK history. UI language is supplied per turn, so English
history can be restored from the Chinese interface. Model settings changed
during an existing session take effect when **Clear conversation** or an explicit
**Restore conversation** initializes a new SDK session. Restore keeps completed
history and uses the current model settings. It requires an idle native host;
an ongoing write is never switched to another model. The profile controls
explain which settings the current session uses.

An incomplete-run marker is saved before admitting a prompt. Safe native
execution references are observed and merged into that same atomic file. On
restore, the dock queries the current Task Center; process-boot and job IDs
prevent a reused numeric task ID being mistaken for an older execution. Known
active tasks and pipeline workers prevent acknowledgement. Missing, foreign or
not-yet-recorded references remain explicitly **unknown**, including after an
application restart. They are never interpreted as zero executions or success.
**Acknowledge and restore** acknowledges those observations and loads earlier
completed history; it does not resume or retry the interrupted operation.

Deterministic verification uses the locked SDK against a loopback model fixture,
the Qt protocol/store regressions and real Python NDVI delivery. Actual cloud
model compatibility and relocated Windows application evidence are recorded
separately in the implementation ledger.

## Branching and export (run history center, GOAL 04 WP D)

The session workbench lists the stored conversations of the current
project from the checkpoint store's envelope facts only. **Restore** from
the list adopts the chosen conversation identity and runs the existing
restore flow; it never sends a model prompt, restores an approval or
replays a task. **Branch** derives a NEW conversation file from the
selected checkpoint: the history entries, digest fields and project travel
with the fork, only the conversation identity is rewritten, and the source
bytes are never rewritten — the fork is a sibling conversation whose
restore starts a new session seeded with the shared history, while the
original continues independently. An interrupted (unacknowledged) marker
refuses the branch with `checkpoint_interruption_pending`; the UI points
at the most recent valid checkpoint instead (GOAL autonomy default 2). A
missing or invalid source refuses with the ordinary checkpoint error
family; nothing is reset. **Branching is message-anchored**: the workbench
lists the source checkpoint's leaf-chain messages, and the selected message
becomes the derived leaf with only its ancestor entries retained. The
source bytes are never rewritten; an invalid/off-chain anchor refuses with
`checkpoint_fork_message_invalid` and the UI points to the most recent valid
checkpoint (ADR 0213 / DECISIONS D-13). **Export** renders
`sicnu.conversation-export/1` from the same document in Markdown or JSON.
The export re-redacts on top of the capture scrub: credential-like keys
become `[redacted]` (separator- and case-insensitive — `privateKey` hits
like `private_key`) and machine-absolute paths are reduced to their
basenames, while URLs keep their whole nested path (`https://host/data/
scene.tif` survives verbatim — only token-starting path candidates scrub).
The payload reaches only the file path the operator explicitly chooses in
the save dialog; cancelling exports nothing.
