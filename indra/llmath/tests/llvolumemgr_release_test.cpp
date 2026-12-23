// Standalone test of LLVolumeMgr::deleteReleasedGroups(). Needs llmath.lib and llcommon.lib from a viewer build.
// Build and run: doc\vulkan\tools\build-volumemgr-test.cmd <output folder>
#include "linden_common.h"
#include "llvolumemgr.h"
#include <cstdio>

struct TestMgr : public LLVolumeMgr
{
    size_t released() const { return mReleasedGroups.size(); }
};

int main()
{
    int failed = 0;
    auto check = [&](bool ok, const char* what) { if (!ok) { ++failed; printf("FAIL %s\n", what); } };

    TestMgr mgr;
    mgr.useMutex();
    LLVolumeParams box;
    box.setType(LL_PCODE_PROFILE_SQUARE, LL_PCODE_PATH_LINE);

    LLPointer<LLVolume> first = mgr.refVolume(box, 0);
    LLVolumeLODGroup* old_group = mgr.getGroup(box);
    check(old_group != nullptr, "group exists");
    mgr.unrefVolume(first);
    check(!mgr.getGroup(box), "released group is not found");
    check(mgr.released() == 1, "released group waits");

    LLPointer<LLVolume> second = mgr.refVolume(box, 0);
    check(mgr.getGroup(box) && mgr.getGroup(box) != old_group, "second request makes a new group");
    mgr.deleteReleasedGroups(1.f);
    check(mgr.released() == 0, "list empties");
    check(mgr.getGroup(box) != nullptr, "group in use survives");
    check(first->getNumRefs() == 1, "a volume still pointed to outlives its group");
    mgr.unrefVolume(second);

    for (int i = 1; i <= 3; ++i)
    {
        LLVolumeParams params = box;
        params.setHollow(0.1f * i);
        LLPointer<LLVolume> volume = mgr.refVolume(params, 0);
        mgr.unrefVolume(volume);
    }
    check(mgr.released() == 4, "four wait");
    mgr.deleteReleasedGroups(0.f);
    check(mgr.released() == 3, "no time left still deletes one");
    check(mgr.cleanup() && mgr.released() == 0, "cleanup empties the list");
    mgr.deleteReleasedGroups(1.f);

    printf(failed ? "%d FAILED\n" : "PASS\n", failed);
    return failed;
}
