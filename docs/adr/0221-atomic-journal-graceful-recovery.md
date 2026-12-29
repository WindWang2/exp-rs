# ADR 0221: Torn `atomic_fs` journals are discarded gracefully, not failed closed

Status: accepted (#2881 upstream ruling `3e6c377442`, 2026-12; writer-side hardening complement from #2883 D-048/D-051). Recorded here because the ruling previously lived only in PR bodies and `.planning` working notes.

## Context

`atomic_fs` group publishes write a journal before any publish step. An earlier hardening direction (X-DATA-01-F15) treated an unparsable or torn journal as fail-closed: refuse recovery and keep the journal for manual intervention. That wedged the recovery contract family (`test_adversarial_m3` M3-B06, `test_atomic_fs_caller_contract`) and was reverted by the #2881 hotfix with an explicit ruling.

## Decision

**A journal that cannot be parsed is deleted and recovery returns false.** The journal is written and fsynced before any publish step, so unparsable journal bytes prove the crash happened before anything was published — there is nothing to roll back, and refusing recovery would strand every torn-write victim behind manual intervention. The residual window (a parsable journal describing a partially published group) keeps normal rollback semantics; the independent `.bak` revival sweep in `publishStagedGroup` covers the remaining edge. Carve-out: the fail-loud boundary stays for journals that cannot even be read or are oversize — an unreadable or `> kMaxJournalBytes` journal still throws `IoError` with the journal kept for manual recovery, exactly as D-048 records it. On the writer side (#2883, complementing the ruling): `writeJournalFile` writes through `.tmp` + fsync + atomic rename so a torn or ENOSPC write can never overwrite the previous good journal.

## Consequences

Recovery availability beats forensic caution: there is no fail-closed path for unparsable journals, pinned by the M3-B06 crash-contract cases and the caller-contract journal suite (the unreadable/oversize fail-loud throw is the deliberate boundary, not a leftover). Fail-closed for torn journals was genuinely tried (X-DATA-01-F15) and reverted — do not reintroduce it.
