////////////////////////////////////////////////////////////////////////////////
// Copyright (C) 2026 Mateusz Malinowski
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.
////////////////////////////////////////////////////////////////////////////////

#include <cstdio>
#include <ctime>
#include <ScopedLock.h>
#include "DriveArbiter.h"

DriveArbiter::DriveArbiter(const int modelTimeoutMs)
: GenericTalker<DriveCommands>(),
  mGamepadInput(*this, GAMEPAD),
  mModelInput(*this, MODEL),
  mStopped(false),
  mManual(true),
  mDeadMan(false),
  mLastGamepad(),
  mLastModelMs(0),
  mWatchdogFired(false),
  mModelTimeoutMs(modelTimeoutMs),
  mRun(false),
  mThreadStarted(false),
  mThread()
{
    pthread_mutex_init(&mMutex, nullptr);
}

DriveArbiter::~DriveArbiter()
{
    stop();
    pthread_mutex_destroy(&mMutex);
}

bool DriveArbiter::start()
{
    if (mThreadStarted)
    {
        return true;
    }
    mRun.store(true);
    mThreadStarted = (0 == pthread_create(&mThread, nullptr, &DriveArbiter::watchdogEntry, this));
    if (!mThreadStarted)
    {
        mRun.store(false);
    }
    return mThreadStarted;
}

void DriveArbiter::stop()
{
    emergencyStop();
    mRun.store(false);
    if (mThreadStarted)
    {
        pthread_join(mThread, nullptr);
        mThreadStarted = false;
    }
}

void DriveArbiter::emergencyStop()
{
    ScopedLock lock(mMutex);
    mStopped = true;
    send(DriveCommands(0.0f, 0.0f));
}

void DriveArbiter::setManual(const bool manual)
{
    ScopedLock lock(mMutex);
    mStopped = false;
    mManual = manual;
    mLastModelMs = nowMs(); // give the model a full timeout to deliver its first command
    mWatchdogFired = false;
    send(DriveCommands(0.0f, 0.0f));
    printf("Drive source: %s \n", manual ? "gamepad" : "model (dead-man button takes over)");
}

void DriveArbiter::setDeadMan(const bool held)
{
    ScopedLock lock(mMutex);
    if (held == mDeadMan)
    {
        return;
    }
    mDeadMan = held;
    if (mStopped || mManual)
    {
        return;
    }
    if (held)
    {
        // Takeover: follow the stick from now on.
        puts("Dead-man held: gamepad has control");
        send(mLastGamepad);
    }
    else
    {
        // Release: stop, and let the model drive again from its next command.
        puts("Dead-man released: model has control");
        mLastModelMs = nowMs();
        mWatchdogFired = false;
        send(DriveCommands(0.0f, 0.0f));
    }
}

void DriveArbiter::onCommand(const Source source, const DriveCommands& driveCommands)
{
    ScopedLock lock(mMutex);
    if (GAMEPAD == source)
    {
        mLastGamepad = driveCommands;
    }
    else
    {
        mLastModelMs = nowMs();
        mWatchdogFired = false;
    }

    if (mStopped)
    {
        return;
    }

    const bool gamepadHasControl = mManual || mDeadMan;
    if ((GAMEPAD == source) == gamepadHasControl)
    {
        send(driveCommands);
    }
}

void DriveArbiter::send(const DriveCommands& driveCommands)
{
    notifyListeners(driveCommands);
}

void* DriveArbiter::watchdogBody()
{
    struct timespec period = {0, 50000000L}; // 50 ms
    while (mRun.load())
    {
        nanosleep(&period, nullptr);
        ScopedLock lock(mMutex);
        if (!mStopped && !mManual && !mDeadMan && !mWatchdogFired && (nowMs() - mLastModelMs) > mModelTimeoutMs)
        {
            puts("Watchdog: no model command in time, stopping the racer");
            mWatchdogFired = true;
            send(DriveCommands(0.0f, 0.0f));
        }
    }
    return nullptr;
}

long long DriveArbiter::nowMs()
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<long long>(ts.tv_sec) * 1000LL + ts.tv_nsec / 1000000L;
}

void* DriveArbiter::watchdogEntry(void* instance)
{
    return static_cast<DriveArbiter*>(instance)->watchdogBody();
}
