// Standalone check that the keyframe curves' flat_map finds the same keys as the std::map it replaced. Build and run:
//   cl /nologo /EHsc /O2 /std:c++17 /I build-vc170-64\packages\include indra\llcharacter\tests\keyframemap_test.cpp /Fe:keyframemap_test.exe
#include <boost/container/flat_map.hpp>
#include <chrono>
#include <cstdio>
#include <map>
#include <random>
#include <vector>

int main()
{
    std::mt19937 rng(1);
    int failed = 0;
    for (int round = 0; round < 500; ++round)
    {
        std::map<float, int> tree;
        boost::container::flat_map<float, int> flat;
        const int count = 1 + (int) (rng() % 60);
        for (int i = 0; i < count; ++i)     // unordered, with duplicate times: the last value wins
        {
            const float time = (float) (rng() % 100) * 0.1f;
            tree[time] = i;
            flat[time] = i;
        }
        if (tree.size() != flat.size()) ++failed;
        for (float t = -0.5f; t < 11.f; t += 0.05f)
        {
            auto a = tree.lower_bound(t);
            auto b = flat.lower_bound(t);
            if ((a == tree.end()) != (b == flat.end()) || (a != tree.end() && (a->first != b->first || a->second != b->second))) ++failed;
        }
        auto b = flat.begin();
        for (auto& a : tree) { if (a.first != b->first || a.second != b->second) ++failed; ++b; }
    }

    // informational: 2000 curves of 40 keys, searched in turn
    struct Key { float time, v[4]; };
    std::vector<std::map<float, Key>> trees(2000);
    std::vector<boost::container::flat_map<float, Key>> flats(2000);
    for (int k = 0; k < 40; ++k)
        for (int c = 0; c < 2000; ++c) { trees[c][k * 0.1f] = Key{}; flats[c][k * 0.1f] = Key{}; }
    float sum = 0.f;
    auto time_ms = [&](auto& curves) {
        const auto start = std::chrono::steady_clock::now();
        for (int pass = 0; pass < 200; ++pass)
            for (auto& curve : curves) sum += curve.lower_bound((pass % 39) * 0.1f + 0.05f)->second.time;
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / 200;
    };
    const double tree_ms = time_ms(trees), flat_ms = time_ms(flats);
    printf("2000 searches: std::map %.4f ms, flat_map %.4f ms (%g)\n", tree_ms, flat_ms, sum);
    printf(failed ? "KEYFRAME_MAP FAIL %d\n" : "KEYFRAME_MAP PASS\n", failed);
    return failed ? 1 : 0;
}
