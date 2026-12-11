# Where files live for this project

Rule from the user, 2026-12-11:

> Store files only in the D drive project local repo, then sync to the Z repo.

## The two copies

| Purpose | Path |
|---------|------|
| Working copy, all edits and builds | `D:\Xdrive\T3-programmable-controller-on-ESP32` |
| Shared copy other people read | `Z:\TemcoSoftware\T3-programmable-controller-on-ESP32` |

`C:\Xdrive\T3-programmable-controller-on-ESP32` is a legacy copy. It is not the
working root. Do not write there. It holds the same commits only by accident.

## How to sync

Push from D to Z. Z is a normal clone, so push to a branch that is not checked
out there:

```
cd D:\Xdrive\T3-programmable-controller-on-ESP32
git push Z:\TemcoSoftware\T3-programmable-controller-on-ESP32 <branch>:refs/heads/<branch>
```

Z is slow (SMB over the NAS). Push once at the end of a work batch, not after
every commit. One push of a short branch took about a minute.

## What this means in practice

1. Every source edit, script, plan and preview image goes under
   `D:\Xdrive\T3-programmable-controller-on-ESP32`.
2. Scratch files go in `scratch\` inside that repo, never in the desktop, the
   agent workspace or `C:\Temp`.
3. A worktree used for a separate task (for example a dashboard branch) is
   created under `D:\Xdrive\T3-programmable-controller-on-ESP32\worktrees\`,
   not in `C:\Temp`.
4. Nothing is written to the NAS except through the push described above.
   PDF output never goes to the NAS.
