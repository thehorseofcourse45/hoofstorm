// Standalone test of fsparallelfor.h and fscullwalk.h. Build and run, with the include and library folders of the viewer build:
//   cl /nologo /EHsc /std:c++17 /O2 /I <folder with a stub llrand.h> indra\newview\tests\fsparallel_test.cpp /Fe:fsparallel_test.exe
// The stub only needs: inline float ll_frand() { return 0.f; }
#include "../fsparallelfor.h"
#include "../fscullwalk.h"
#include <cstdio>
#include <functional>
#include <memory>
#include <random>

static int sFailed = 0;
#define CHECK(ok, ...) do { if (!(ok)) { ++sFailed; printf("FAIL "); printf(__VA_ARGS__); printf("\n"); } } while (0)

// Every item once, and the same numbers as a plain loop.
static void testChunks()
{
    struct Particle { float pos, vel, age, max_age; bool dead; };
    for (size_t total : { 0, 1, 127, 128, 129, 1000, 4096, 8191 })
    {
        std::vector<Particle> serial(total);
        for (size_t i = 0; i < total; ++i) serial[i] = { (float)i, 0.01f * (i % 97), 0.f, 0.1f + 0.01f * (i % 53), false };
        std::vector<Particle> parallel = serial;
        std::vector<int> calls(total, 0);
        auto step = [](Particle& p) { p.vel *= 0.99f; p.pos += p.vel * 0.02f; p.age += 0.02f; p.dead = p.age > p.max_age; };
        for (int frame = 0; frame < 20; ++frame)
        {
            for (auto& p : serial) step(p);
            auto fn = [&](size_t begin, size_t end) { for (size_t i = begin; i < end; ++i) { step(parallel[i]); ++calls[i]; } };
            FSParallelPool::get().runChunks(total, 128, fn);
        }
        bool same = true;
        for (size_t i = 0; i < total; ++i)
            same &= calls[i] == 20 && serial[i].pos == parallel[i].pos && serial[i].age == parallel[i].age && serial[i].dead == parallel[i].dead;
        CHECK(same, "chunks, %zu items", total);
    }
}

// A tree whose nodes behave like LLSpatialGroup with occlusion queries.
struct Node
{
    int id = 0;
    Node* parent = nullptr;
    std::vector<std::unique_ptr<Node>> children;
    unsigned elements = 0;
    int in_frustum = 0, objects_in_frustum = 0;
    bool skip = false;
    bool occluded = false, pending = false, answered = false, seen = false;     // the query and its answer
};
typedef std::vector<std::pair<char, int>> Log;  // everything that happened on the main thread, in order

struct Coverage { int visible = 0, turned_hidden = 0, turned_visible = 0, stayed_hidden = 0; };

// The serial walk: LLViewerOctreeCull::traverse, LLOctreeCull::earlyFail and checkOcclusion.
struct Serial
{
    Log& log;
    Coverage& cover;
    int res = 0;

    static void setOccluded(Node* n, bool on)   // STATE_MODE_DIFF
    {
        if (n->occluded == on) return;
        n->occluded = on;
        for (auto& c : n->children) setOccluded(c.get(), on);
    }
    void check(Node* n)
    {
        if (n->parent && n->parent->occluded) { n->pending = false; return; }
        if (!n->pending) return;
        log.push_back({ 'q', n->id });
        if (!n->answered) return;
        const bool before = n->occluded;
        setOccluded(n, !n->seen);
        if (before && !n->occluded) ++cover.turned_visible;
        if (!before && n->occluded) ++cover.turned_hidden;
        if (before && n->occluded) ++cover.stayed_hidden;
        n->pending = false;
    }
    bool earlyFail(Node* n)
    {
        check(n);
        if (!n->parent || !n->occluded) return false;
        log.push_back({ 'o', n->id });
        return true;
    }
    void process(Node* n) { log.push_back({ 'v', n->id }); ++cover.visible; }
    void children(Node* n)
    {
        if (n->elements && (n->children.empty() || res != 1 || n->objects_in_frustum)) process(n);
        for (auto& c : n->children) traverse(c.get());
    }
    void traverse(Node* n)
    {
        if (earlyFail(n)) return;
        if (res == 2 || (res && n->skip)) { children(n); return; }
        res = n->in_frustum;
        if (res) children(n);
        res = 0;
    }
};

struct Ops
{
    Serial* serial;
    static Node* group(const Node* n) { return const_cast<Node*>(n); }
    static unsigned childCount(const Node* n) { return (unsigned)n->children.size(); }
    static const Node* child(const Node* n, unsigned i) { return n->children[i].get(); }
    static unsigned elementCount(const Node* n) { return n->elements; }
    static bool hidden(Node* n) { return n->occluded && n->parent; }
    static bool pending(Node* n) { return n->pending; }
    static bool skipFrustum(Node* n) { return n->skip; }
    static int frustum(Node* n) { return n->in_frustum; }
    static int frustumObjects(Node* n) { return n->objects_in_frustum; }
    bool earlyFail(Node* n) { return serial->earlyFail(n); }
    void process(Node* n) { serial->process(n); }
    void walk(Node* n, int res) { serial->res = res; serial->traverse(n); }
};

static std::unique_ptr<Node> grow(std::mt19937& rng, Node* parent, int depth, int& ids)
{
    auto chance = [&](int percent) { return (int)(rng() % 100) < percent; };
    std::unique_ptr<Node> n(new Node);
    n->id = ids++;
    n->parent = parent;
    n->in_frustum = chance(20) ? 0 : chance(30) ? 2 : 1;
    n->objects_in_frustum = chance(30) ? 0 : 1;
    n->occluded = (parent && parent->occluded) || chance(8);
    n->pending = chance(25);
    n->answered = chance(70);
    n->seen = chance(50);
    const int count = depth == 0 ? 0 : chance(15) ? 1 : (int)(rng() % 6);
    n->elements = count == 0 ? 1 + rng() % 5 : count == 1 ? 0 : rng() % 3;
    for (int i = 0; i < count; ++i) n->children.push_back(grow(rng, n.get(), depth - 1, ids));
    if (count == 1) n->children[0]->skip = true;    // rebound() sets it on an only child
    return n;
}

static void state(const Node* n, Log& out)
{
    out.push_back({ (char)((n->occluded ? 1 : 0) + (n->pending ? 2 : 0)), n->id });
    for (auto& c : n->children) state(c.get(), out);
}

static void testCullWalk()
{
    Coverage cover, unused;
    size_t nodes = 0;
    static FSCullWalk<Ops, Node, Node> walk;
    for (unsigned seed = 0; seed < 3000; ++seed)
    {
        const int trees = 1 + seed % 4;     // several partitions in one run
        std::vector<std::unique_ptr<Node>> a, b;
        for (int t = 0; t < trees; ++t)
        {
            int ids_a = t * 1000000, ids_b = ids_a;
            std::mt19937 rng_a(seed * 10 + t), rng_b(seed * 10 + t);
            a.push_back(grow(rng_a, nullptr, seed % 8, ids_a));
            b.push_back(grow(rng_b, nullptr, seed % 8, ids_b));
            nodes += ids_a - t * 1000000;
        }
        // Only the order within a tree counts: add() reads the occlusion results of all roots first.
        std::vector<Log> expected(trees), found(trees);
        for (int t = 0; t < trees; ++t)
        {
            Serial serial{ expected[t], cover };
            serial.traverse(a[t].get());
            state(a[t].get(), expected[t]);
        }
        std::vector<Serial> serials;
        for (int t = 0; t < trees; ++t) serials.push_back(Serial{ found[t], unused });
        walk.clear();
        for (int t = 0; t < trees; ++t) walk.add(Ops{ &serials[t] }, b[t].get());
        walk.run(FSParallelPool::get());
        for (int t = 0; t < trees; ++t)
        {
            walk.apply(t);
            state(b[t].get(), found[t]);
            CHECK(expected[t] == found[t], "cull walk, seed %u tree %d", seed, t);
        }
        if (sFailed > 10) return;
    }
    CHECK(cover.visible && cover.turned_hidden && cover.turned_visible && cover.stayed_hidden, "cull walk does not cover every case");
    printf("cull walk: %zu nodes, %d visible, %d turned hidden, %d turned visible, %d stayed hidden\n",
        nodes, cover.visible, cover.turned_hidden, cover.turned_visible, cover.stayed_hidden);
}

int main()
{
    printf("%zu workers\n", FSParallelPool::get().workerCount());
    testChunks();
    testCullWalk();
    printf(sFailed ? "PARALLEL FAIL\n" : "PARALLEL PASS\n");
    return sFailed ? 1 : 0;
}
