# Design: third batch from Slipstream

Status: approved 2026-12-23. Built as `Hoofstorm.batch3.exe`; not run in-world yet.

There is no batch 2: #772 and #332 shipped in batch 1, #320 and #336 are dropped. No record was found of what "#318 cleanup" meant beyond the fix that shipped.

Source: the [Slipstream issue tracker](https://git.slipstreamviewer.org/sky_line/Slipstream/issues), 1,684 issues on 2026-12-23. LGPL 2.1 like Hoofstorm. Each port names the Slipstream commit and its author (all four are by backspace119) in the commit message.

Goal: fix inherited faults that are still in our code. **This batch promises no FPS.** None of these functions show up in the `round3` main-thread profile, which only lists functions above about 1.8% inclusive or 0.5% self.

## Scope

| Part | Slipstream | Fault in our code | What the user gets |
| --- | --- | --- | --- |
| A | #883, `3987d194db` | A sound that fails to decode keeps its decode slot until the viewer closes | New sounds keep playing after many bad ones |
| B | #300, part of `4763dc1165` | The texture cache removes the oldest downloads, not the least recently used | Often-visited places stay cached |
| C | #316, `1280bbd17a2a` | Each removed map object is searched for in a list, and the list is shifted | Less work when a region is dropped |
| D | #317, `a5cc7f65ee73` | Child objects whose parent never arrives are kept, and searched, for the whole session | Same, and no growth over a session |

All four faults were confirmed by reading our source. None was observed in-world or measured.

### A. Sound decode slots

`LLAudioDecodeMgr::Impl::enqueueFinishAudio` (`llaudiodecodemgr.cpp`) stores a failed decode back in `mDecodes` as NULL. NULL also means "still decoding", and `tryFinishAudio` never finishes it. There are twice as many slots as threads in the "General" pool. Once that many sounds have failed, nothing new is decoded.

Change: a NULL result marks the sound as failed and frees the slot. `markSoundCorrupt` moves from the worker thread to the main thread, because `mCorruptData` has no lock. Slipstream's memory counters are left out.

### B. Texture cache order

`updateEntryTimeStamp` (`lltexturecache.cpp`) does nothing until the cache holds 75% of its maximum number of entries. Below that, an entry keeps the time it was first written. Both purges (at startup and during a session) sort by that time.

The user's cache on 2026-12-23: 65,056 of 1,048,576 entries (6%), but 5.2 GB of the 8.3 GB limit. The size limit is therefore reached long before times are updated. The startup purge begins at 80% of the limit, 6.7 GB.

Change: remove the 75% test. Times are collected in memory and written in batches by the existing `writeUpdatedEntries`; both purges write them out before reading. Also port the oldest-first order for reusing entries when the entry limit is reached (`mLRUOrder`). Existing entries keep their old times until they are next used. Risk: the main thread writes the collected times every 5 minutes, which may cause a short hitch after visiting many places. Not measured.

Not included: the rest of #300, which keeps the cache index in memory and files open. It is larger, and its benefit here is not measured.

### C. Map object list

`removeFromMap` (`llviewerobjectlist.h`) does a linear search and a vector erase. Change: each object stores its index, and the last entry moves into the hole, as `removeFromActiveList` already does. The minimap may draw overlapping objects in another order.

### D. Orphaned child objects

`mOrphanParents` and `mOrphanChildren` are searched linearly and never emptied when a region goes. Change: one hash map from parent to children, with the region's entries removed in `clearAllMapObjectsInRegion`, which `LLWorld::removeRegion` calls. The unused `OrphanInfo` class goes too. The debug block that uses the old lists is already commented out and is removed with them.

## Order

1. New branch `slipstream-batch-3` from `origin/master`. One commit per part. C and D share a header and a test (`fsobjectlists.h`), so they are one commit.
2. Merge `upstream/master`: three commits (`735d862846`, `841a506905`, `2cb7015393`), four Preferences XML files, no overlap with this batch.
3. One viewer build, then all Vulkan suites.

This is one build for everything, as the user asked, and not one build per commit. If something breaks, the commits can be reverted one at a time. Keep the current `Hoofstorm.exe` as the rollback, and copy the changed `skins` files into `Release` by hand.

## Tests

- Stand-alone test for C: add, remove first, middle, last and twice; every stored index stays correct.
- Stand-alone test for D: parent arrives, parent never arrives and region goes, same child added twice; the orphan count returns to 0.
- A and B depend on viewer classes and get no stand-alone test. After the in-world run, read `texture.entries` and check that times of old entries moved forward.
- All Vulkan suites. `llvulkan_frame_pacing_test` is expected to keep failing.

In-world, by the user:

- Teleport away and back, twice: linked objects are complete, no parts missing or floating.
- The minimap still draws objects.
- Sounds, gestures and a scripted music player still play.
- Textures at a familiar place load from cache after a relog.

## Not in this batch

Also present in our code, and left out for now:

| Slipstream | Why |
| --- | --- |
| #891, #381 sounds that never play, one fetch at a time | Large, linked rewrite of the sound engine. Part A fixes the permanent failure. Next candidate if sounds still go missing |
| #303 mesh cache writes zeros | Needs `LLFileSystem::setSize`, which we do not have. Do it together with #301 |
| #299 retry sleep in worker threads | Firestorm has its own mitigation, a 2 ms sleep in place of 16 ms |
| #333 animation data is never freed | Worker threads read that data, so freeing it is risky. Measure its size first |
| #373 statistics merged every frame | Cost unknown. Measure first |
| #375 queued-thread lambda per frame | Tiny gain, and Slipstream's first version hung at startup |
| #361 object under the cursor picked every frame | Cost unknown, and Firestorm has its own hover code around it |

## All 90 audit issues, #299 to #388

| Result | Issues |
| --- | --- |
| Take now | 300 (part), 316, 317 |
| Shipped in batch 1 | 318, 332 |
| Already fixed in our code | 304, 313 |
| Present, deferred, reasons above | 299, 303, 333, 361, 373, 375, 381 |
| Present, small or unmeasured, no action | 302, 305, 309, 310, 314, 322, 323, 325, 326, 327, 330, 345, 351, 356, 363, 367, 374, 382, 384 |
| Dropped: too small to see in the profile | 320, 336 |
| Does not apply: Slipstream's renderer or Linux only | 324, 386 |
| **Not checked in our code** | 301, 306, 307, 308, 311, 312, 315, 319, 321, 328, 329, 331, 334, 335, 337-344, 346-350, 352-355, 357-360, 362, 364-366, 368-372, 376-380, 383, 385, 387, 388 |

Most of the unchecked ones are inventory and UI. Inventory changes can lose or duplicate items, so they should not be ported without tests on an alternate account.

Outside the audit, only titles of issues labelled performance, crash, upstream or parity were read, plus about 15 bug reports in full. Issues labelled ray tracing, feature or UI were skipped. Most of the rest concern Slipstream's own renderer. An inherited bug filed only as a user report could have been missed.
