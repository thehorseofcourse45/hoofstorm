/**
 * @file sound_transfers_test.cpp
 * @brief Test of LLSoundTransfers.
 *
 * $LicenseInfo:firstyear=2026&license=viewerlgpl$
 * $/LicenseInfo$
 */

#include "../llsoundtransfers.h"

#include <cstdio>

static int sChecks = 0, sFailed = 0;

static void expect(const char* what, bool ok)
{
    ++sChecks;
    if (!ok)
    {
        ++sFailed;
        printf("FAIL %s\n", what);
    }
}

int main()
{
    typedef LLSoundTransfers<int> Transfers;
    size_t given_up = 0;
    {
        Transfers t;
        for (int id = 0; id < 6; ++id)
        {
            expect("a free place can be used", t.mayStart(id, 0.0));
            t.started(id, 0.0);
        }
        expect("never more than six", t.full() && !t.mayStart(6, 0.0));
        t.succeeded(3);
        expect("an answer frees one place", !t.full() && t.mayStart(6, 1.0));
        expect("a running sound is not started twice", !t.mayStart(2, 1.0));
    }
    {
        Transfers t;
        t.started(1, 0.0);
        t.started(2, 20.0);
        expect("nothing is given up early", t.giveUpOverdue(29.9, given_up).empty() && given_up == 0 && t.isRunning(1));
        expect("no answer for 30 seconds", t.giveUpOverdue(30.0, given_up).empty() && given_up == 1 && !t.isRunning(1) && t.isRunning(2));
        expect("then it waits", !t.mayStart(1, 39.9) && t.mayStart(1, 40.0));
        expect("a late error is not counted again", !t.failed(1, false, 35.0) && t.mayStart(1, 40.0));
        t.succeeded(1);
        expect("a late answer clears the failure", t.mayStart(1, 36.0) && t.isRunning(2));
    }
    {
        Transfers t;
        double now = 0.0;
        for (double wait : {10.0, 60.0, 300.0})
        {
            t.started(1, now);
            expect("a failure is tried again", !t.failed(1, false, now));
            expect("after a pause", !t.mayStart(1, now + wait - 0.1) && t.mayStart(1, now + wait));
            now += wait;
        }
        t.started(1, now);
        expect("four failures are final", t.failed(1, false, now));
    }
    {
        Transfers t;
        t.started(1, 0.0);
        expect("the server's no is final", t.failed(1, true, 0.0) && !t.isRunning(1));
        t.started(2, 0.0);
        t.giveUpOverdue(30.0, given_up);
        expect("also when it comes late", t.failed(2, true, 31.0));
    }
    {
        Transfers t;
        double now = 0.0;
        std::vector<int> hopeless;
        for (int i = 0; i < 4; ++i)
        {
            t.started(1, now);
            now += 30.0;
            hopeless = t.giveUpOverdue(now, given_up);
            expect("only the fourth silence is final", hopeless.empty() == (i < 3));
            now += 300.0;
        }
        expect("and names the sound", hopeless.size() == 1 && hopeless[0] == 1);
    }
    printf("SOUND_TRANSFERS_CHECKS=%d %s\n", sChecks, sFailed ? "FAIL" : "PASS");
    return sFailed ? 1 : 0;
}
