/**
 * @file llsoundtransfers.h
 * @brief Which sounds are being downloaded, and when a failed one may be tried again. See doc/vulkan/sound-design.md.
 *
 * $LicenseInfo:firstyear=2026&license=viewerlgpl$
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 * $/LicenseInfo$
 */

#ifndef LL_LLSOUNDTRANSFERS_H
#define LL_LLSOUNDTRANSFERS_H

#include <cstddef>
#include <iterator>
#include <map>
#include <vector>

// Times are seconds from any fixed start. Id needs operator<.
template<class Id>
class LLSoundTransfers
{
public:
    static constexpr size_t MAX_RUNNING = 6;
    static constexpr double GIVE_UP_SECONDS = 30.0;     // without an answer, so that a lost one cannot block the others
    static constexpr double RETRY_SECONDS[] = {10.0, 60.0, 300.0};

    bool full() const                   { return mRunning.size() >= MAX_RUNNING; }
    bool isRunning(const Id& id) const  { return mRunning.count(id) != 0; }

    bool mayStart(const Id& id, double now) const
    {
        if (full() || isRunning(id)) return false;
        auto failure = mFailures.find(id);
        return failure == mFailures.end() || now >= failure->second.next_try;
    }

    void started(const Id& id, double now) { mRunning[id] = now; }

    // The sound arrived, possibly after it was given up
    void succeeded(const Id& id)
    {
        mRunning.erase(id);
        mFailures.erase(id);
    }

    // True when it should not be tried again. final: the server said that it cannot be had.
    bool failed(const Id& id, bool final, double now)
    {
        if (!mRunning.erase(id) && !final) return false;    // given up before, that failure is counted already
        return final ? forget(id) : countFailure(id, now);
    }

    // Gives up downloads that got no answer. Returns those that should not be tried again.
    std::vector<Id> giveUpOverdue(double now, size_t& given_up)
    {
        std::vector<Id> hopeless;
        for (auto it = mRunning.begin(); it != mRunning.end();)
        {
            if (now - it->second < GIVE_UP_SECONDS)
            {
                ++it;
                continue;
            }
            const Id id = it->first;
            it = mRunning.erase(it);
            ++given_up;
            if (countFailure(id, now)) hopeless.push_back(id);
        }
        return hopeless;
    }

private:
    struct Failure
    {
        size_t count = 0;
        double next_try = 0.0;
    };

    bool forget(const Id& id)
    {
        mFailures.erase(id);
        return true;
    }

    bool countFailure(const Id& id, double now)
    {
        Failure& failure = mFailures[id];
        if (failure.count >= std::size(RETRY_SECONDS)) return forget(id);
        failure.next_try = now + RETRY_SECONDS[failure.count++];
        return false;
    }

    std::map<Id, double> mRunning;      // start time
    std::map<Id, Failure> mFailures;
};

#endif // LL_LLSOUNDTRANSFERS_H
