// Finds the visible groups of several trees on worker threads, with the same result and order as the serial walk
// (LLViewerOctreeCull::traverse). Main thread: add() every tree, run() once, apply() every tree.
//
// Workers only read. They write a list of events per piece of tree, and apply() carries the events out on the main thread. Reading an
// occlusion result changes the tree and can show or hide a branch, so a worker does not do it: it notes the group, and apply() either
// drops the events of that branch or walks it itself.
//
// Ops, one per tree. Calls from workers must not write:
//   group(node), childCount(node), child(node, i), elementCount(node)
//   hidden(group)          the last occlusion result says hidden
//   pending(group)         earlyFail() has something to do although the group is not hidden
//   skipFrustum(group), frustum(group), frustumObjects(group)      0 outside, 1 partly, 2 fully inside
// Main thread only:
//   earlyFail(group)       as in the serial walk: true drops the branch
//   process(group)         the objects of the group are visible
//   walk(group, res)       serial walk of the branch, starting with earlyFail(). res: result of the parent
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

template<class Ops, class Node, class Group>
class FSCullWalk
{
public:
    void clear()
    {
        mTrees.clear();
        mPiecesUsed = mWalks = 0;
    }

    void add(const Ops& ops, const Node* root)
    {
        const size_t tree = mTrees.size();
        mTrees.push_back({ ops, mPiecesUsed, mPiecesUsed });
        Group* group = mTrees[tree].ops.group(root);
        // Its occlusion result can hide every branch, so it is read before the workers look.
        if (!mTrees[tree].ops.earlyFail(group)) open(tree, root, group, 0, SPLIT_LEVELS);
        mTrees[tree].end = mPiecesUsed;
    }

    template<class Pool> void run(Pool& pool)
    {
        auto task = [this](size_t i)
        {
            Piece& piece = mPieces[i];
            if (piece.node) collect(mTrees[piece.tree].ops, piece.node, piece.res, piece.events);
        };
        if (mWalks >= MIN_PARALLEL_WALKS) pool.run(mPiecesUsed, task);
        else for (size_t i = 0; i < mPiecesUsed; ++i) task(i);
    }

    void apply(size_t tree)
    {
        Ops& ops = mTrees[tree].ops;
        for (size_t p = mTrees[tree].begin; p < mTrees[tree].end; ++p)
        {
            const std::vector<Event>& events = mPieces[p].events;
            for (size_t i = 0; i < events.size();)
            {
                const Event& event = events[i];
                ++i;
                switch (event.kind)
                {
                case VISIBLE: ops.process(event.group); break;
                case HIDDEN:  ops.walk(event.group, event.res); break;
                case PENDING: if (ops.earlyFail(event.group)) i = event.end; break;
                }
            }
        }
    }

private:
    enum Kind : uint8_t { VISIBLE, HIDDEN, PENDING };
    struct Event
    {
        Group* group;
        uint32_t end;   // PENDING: index of the first event after the branch
        int8_t res;     // HIDDEN: frustum result of the parent
        Kind kind;
    };
    struct alignas(64) Piece    // two workers never write to the same cache line
    {
        const Node* node;       // null: walked by the main thread in add()
        size_t tree;
        int res;
        std::vector<Event> events;
    };
    struct Tree { Ops ops; size_t begin, end; };

    static constexpr int SPLIT_LEVELS = 4;              // a region of 256 m in pieces of about 16 m
    static constexpr size_t MIN_PARALLEL_WALKS = 16;    // waking the workers costs more than walking fewer

    Piece& addPiece(size_t tree, const Node* node, int res)
    {
        if (mPiecesUsed == mPieces.size()) mPieces.emplace_back();
        Piece& piece = mPieces[mPiecesUsed++];
        piece.node = node;
        piece.tree = tree;
        piece.res = res;
        piece.events.clear();
        return piece;
    }

    // The rest are the steps of LLViewerOctreeCull::traverse. It keeps the frustum result in a member, which is 0 again after the
    // first child unless the parent was fully inside.
    static int childRes(int res, uint32_t child) { return res == 2 || child == 0 ? res : 0; }

    static bool enter(Ops& ops, Group* group, int& res)
    {
        if (res == 2 || (res && ops.skipFrustum(group))) return true;
        res = ops.frustum(group);
        return res != 0;
    }

    static bool objectsVisible(Ops& ops, const Node* node, Group* group, int res)
    {
        if (ops.elementCount(node) == 0) return false;
        return ops.childCount(node) == 0 || res != 1 || ops.frustumObjects(group);
    }

    // Main thread: walks the top of a tree and leaves the branches to the workers.
    void open(size_t tree, const Node* node, Group* group, int res, int levels)
    {
        Ops& ops = mTrees[tree].ops;
        if (!enter(ops, group, res)) return;
        if (objectsVisible(ops, node, group, res))
        {
            const bool append = mPiecesUsed > mTrees[tree].begin && !mPieces[mPiecesUsed - 1].node;
            Piece& piece = append ? mPieces[mPiecesUsed - 1] : addPiece(tree, nullptr, 0);
            piece.events.push_back({ group, 0, 0, VISIBLE });
        }
        const uint32_t children = ops.childCount(node);
        if (children > 1) --levels;
        for (uint32_t i = 0; i < children; ++i)
        {
            const Node* child = ops.child(node, i);
            Group* child_group = ops.group(child);
            if (levels > 0 && ops.childCount(child) && !ops.hidden(child_group) && !ops.pending(child_group))
            {
                open(tree, child, child_group, childRes(res, i), levels);
            }
            else
            {
                addPiece(tree, child, childRes(res, i));
                ++mWalks;
            }
        }
    }

    // Worker thread.
    static void collect(Ops& ops, const Node* node, int res, std::vector<Event>& events)
    {
        Group* group = ops.group(node);
        if (ops.hidden(group))
        {
            events.push_back({ group, 0, (int8_t)res, HIDDEN });
            return;
        }
        const size_t at = events.size();
        const bool pending = ops.pending(group);
        if (pending) events.push_back({ group, 0, 0, PENDING });
        if (enter(ops, group, res))
        {
            if (objectsVisible(ops, node, group, res)) events.push_back({ group, 0, 0, VISIBLE });
            const uint32_t children = ops.childCount(node);
            for (uint32_t i = 0; i < children; ++i) collect(ops, ops.child(node, i), childRes(res, i), events);
        }
        if (pending) events[at].end = (uint32_t)events.size();
    }

    std::vector<Tree> mTrees;
    std::vector<Piece> mPieces;     // kept from frame to frame with their memory
    size_t mPiecesUsed = 0, mWalks = 0;
};
