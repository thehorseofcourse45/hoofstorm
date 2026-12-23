/**
 * @file fsobjectlists.h
 * @brief Map object and orphan bookkeeping for LLViewerObjectList. See doc/vulkan/slipstream-batch-3-design.md.
 *
 * $LicenseInfo:firstyear=2026&license=viewerlgpl$
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 * $/LicenseInfo$
 */
#ifndef FS_OBJECTLISTS_H
#define FS_OBJECTLISTS_H

#include <algorithm>
#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>

// Unordered list whose objects store their own index, so removal needs no search. After Slipstream 1280bbd17a2a (backspace119).
template <class LIST, class OBJECT>
void fsMapListAdd(LIST& list, OBJECT* objectp)
{
    objectp->setMapListIndex((int) list.size());
    list.push_back(objectp);
}

template <class LIST, class OBJECT>
void fsMapListRemove(LIST& list, OBJECT* objectp)
{
    const int index = objectp->getMapListIndex();
    if (index < 0)
    {
        return; // not in the list
    }
    objectp->setMapListIndex(-1);
    if (index >= (int) list.size())
    {
        return; // killAllObjects() cleared the list, and killing an avatar removes its attachments before their index is reset
    }
    if (index != (int) list.size() - 1)
    {
        list[index] = list.back();
        list[index]->setMapListIndex(index);
    }
    list.pop_back();
}

// Children waiting for a parent, by parent key: region index in the high 32 bits, local ID in the low 32.
// After Slipstream a5cc7f65ee73 (backspace119).
template <class ID>
class FSOrphanMap
{
public:
    void add(uint64_t parent, const ID& child)
    {
        std::vector<ID>& children = mChildren[parent];
        if (std::find(children.begin(), children.end(), child) == children.end())
        {
            children.push_back(child);
            ++mCount;
        }
    }

    // Removes and returns the children of this parent.
    std::vector<ID> take(uint64_t parent)
    {
        std::vector<ID> children;
        auto iter = mChildren.find(parent);
        if (iter != mChildren.end())
        {
            children = std::move(iter->second);
            mChildren.erase(iter);
            mCount -= (int) children.size();
        }
        return children;
    }

    void removeRegion(uint32_t region_index)
    {
        for (auto iter = mChildren.begin(); iter != mChildren.end(); )
        {
            if ((uint32_t) (iter->first >> 32) == region_index)
            {
                mCount -= (int) iter->second.size();
                iter = mChildren.erase(iter);
            }
            else
            {
                ++iter;
            }
        }
    }

    int parentCount() const { return (int) mChildren.size(); }
    int count() const { return mCount; }

private:
    std::unordered_map<uint64_t, std::vector<ID>> mChildren;
    int mCount = 0;
};

#endif // FS_OBJECTLISTS_H
