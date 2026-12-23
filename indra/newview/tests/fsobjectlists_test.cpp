// Standalone test of fsobjectlists.h. Build and run:
//   cl /nologo /EHsc /std:c++17 indra\newview\tests\fsobjectlists_test.cpp /Fe:fsobjectlists_test.exe
#include "../fsobjectlists.h"
#include <cstdio>

struct Object
{
    int index = -1;
    int getMapListIndex() const { return index; }
    void setMapListIndex(int i) { index = i; }
};

int main()
{
    int failed = 0;
    auto check = [&](bool ok, const char* what) { if (!ok) { ++failed; printf("FAIL %s\n", what); } };

    Object o[5];
    std::vector<Object*> list;
    auto consistent = [&](size_t size) {
        bool ok = list.size() == size;
        for (size_t i = 0; i < list.size(); ++i) ok = ok && list[i]->index == (int) i;
        size_t listed = 0;
        for (Object& obj : o) listed += obj.index >= 0;
        return ok && listed == size;
    };
    for (Object& obj : o) fsMapListAdd(list, &obj);
    check(consistent(5), "add");
    fsMapListRemove(list, &o[0]); check(consistent(4), "remove first");
    fsMapListRemove(list, &o[2]); check(consistent(3), "remove middle");
    fsMapListRemove(list, list.back()); check(consistent(2), "remove last");
    fsMapListRemove(list, &o[0]); check(consistent(2), "remove twice");
    fsMapListAdd(list, &o[0]); check(consistent(3), "add again");
    while (!list.empty()) fsMapListRemove(list, list.front());
    check(consistent(0), "remove all");

    for (Object& obj : o) fsMapListAdd(list, &obj);
    list.clear();   // as LLViewerObjectList::killAllObjects() does
    for (Object& obj : o) fsMapListRemove(list, &obj);
    check(consistent(0), "remove after the list was cleared");

    FSOrphanMap<int> orphans;
    const uint64_t region1 = 1ull << 32, region2 = 2ull << 32;
    orphans.add(region1 | 7, 100);
    orphans.add(region1 | 7, 100);
    orphans.add(region1 | 7, 101);
    orphans.add(region1 | 8, 102);
    orphans.add(region2 | 7, 200);
    check(orphans.count() == 4 && orphans.parentCount() == 3, "same child added once");
    check(orphans.take(region1 | 9).empty() && orphans.count() == 4, "unknown parent");
    check(orphans.take(region1 | 7) == std::vector<int>({ 100, 101 }) && orphans.count() == 2, "parent arrives");
    check(orphans.take(region1 | 7).empty(), "taken once");
    orphans.removeRegion(1);
    check(orphans.count() == 1 && orphans.parentCount() == 1, "region goes, other region stays");
    orphans.removeRegion(2);
    check(orphans.count() == 0 && orphans.parentCount() == 0, "all gone");

    printf(failed ? "OBJECT_LISTS FAIL\n" : "OBJECT_LISTS PASS\n");
    return failed ? 1 : 0;
}
