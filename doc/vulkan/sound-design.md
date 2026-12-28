# Design: sounds that never play

Status: approved 2026-12-28. Steps 1 to 5 are written and compile, `sound_transfers_test` passes (28 checks). Not in a viewer build.

Goal: a sound that the viewer is asked to play is heard, or the log says why not.

## What is known

From reading `llaudioengine.cpp` and `llaudiodecodemgr.cpp`. None of these faults has been reproduced yet.

| # | Fault | What the user would notice |
| --- | --- | --- |
| A | Only one sound is downloaded at a time (`mCurrentTransfer`), although the viewer can fetch 12 assets at once. A sound that waits longer than 15 seconds is dropped (`MAX_UNPLAYED_AGE`), without a log line | In a new, busy place many sounds are missing at first |
| B | Nothing watches the current download. `mCurrentTransferTimer` is reset but never read. If the answer never comes, no other sound is downloaded for the rest of the session | All new sounds are silent until a restart; known ones still play |
| C | One failed download marks a sound as failed, and it is never requested again in this session, even if the cause was a short network problem | One particular sound stays silent |
| D | A damaged decoded file (`.dsf`) stays in the cache and is tried again and again. It is only rebuilt when it is missing | One particular sound stays silent, even after a restart |
| E | "No free buffer" is remembered as a failure of the sound itself (there is a TODO about it) | A looped sound can stay silent |

**What the logs say:** four logs, with more than 130,000 lines together, contain no failed sound download and no decoding error. The sound cache holds 2,031 files, and in every one the length matches its header. So C, D and E are not happening on this PC at the moment. A and B leave no trace in the log, so they may or may not happen.

That is why this is a set of small repairs, not a rewrite. The user has not reported a particular missing sound.

## Steps

Each is a small commit after a full build.

| # | Step | Solves |
| --- | --- | --- |
| 1 | Count and log every 5 minutes: requested, played, dropped after waiting, failed, longest wait. One line, only when there were sounds | Shows whether A and B happen |
| 2 | Up to 6 downloads at once, nearest and loudest first as today. A download without an answer for 30 seconds is given up and frees its place | A, B |
| 3 | After a failed download, try again after 10 seconds, then 1 minute, then 5 minutes. "Not found" and "forbidden" are final, so they are not repeated. A failed download no longer counts as a damaged sound: today `LLAudioSource::update` calls `markSoundCorrupt` for it, and 25 of those block the sound for the session | C |
| 4 | A decoded file that cannot be loaded is deleted and decoded again, once per session. Decoded files are written under a temporary name first | D |
| 5 | "No free buffer" is tried again in the next second | E |

Details:

- `mCurrentTransfer` becomes a small list of running downloads with their start time. The four searches in `startNextTransfer` stay, but skip what is already running.
- `LLAudioEngine::assetCallback` gets only a general error code today. "Forbidden" and "not found" have to be passed on from `LLViewerAssetStorage::assetRequestCoro`, without changing what other asset types see.
- The answer to a download that was given up can still arrive. It is used if the sound is still wanted, and must not free a second place.
- A one-shot sound that arrives late still plays, up to the 15 seconds of today. The limit stays: a door that bangs half a minute later is worse than silence.

## Limits

- The 30 sounds that can play at once stay as they are. Step 1 shows whether that is too few.
- Muted, blocked and parcel-restricted sounds stay silent, as intended.
- Music and media streams are a different part of the viewer and are not touched.

## Tests

- The download list becomes a small class without viewer libraries, like `llalphaaverage.h`. Test: never more than 6, the order by priority, giving up after 30 seconds, late answers, the waiting times after failures.
- Not covered by a test, because it needs the whole sound engine: rebuilding a cut-off `.dsf`, and the retry without a free buffer.
- In-world, by the user: a new place with many sounds, gestures, a door or button, a looped sound, a scripted music player. Then the log line from step 1.

## Order

1 to 5 in one or two builds. If step 1 shows no dropped sounds in normal use, the user sees no difference; the repairs still protect against bad connections.
