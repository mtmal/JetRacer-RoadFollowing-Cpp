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

#pragma once

#include <atomic>
#include <pthread.h>
#include <DriveCommands.h>
#include <GenericListener.h>
#include <GenericTalker.h>

/**
 * Decides which source may drive the racer, and is the only talker the racer listens to.
 *
 * - Manual mode (RC, RC_IMAGES): gamepad commands drive the racer.
 * - Auto mode (ML): model commands drive the racer. The gamepad takes over only while the
 *   dead-man button is held; on release the racer is stopped and the model takes over again
 *   with its next command.
 * - Watchdog: in auto mode, if no model command arrives within the timeout, the racer is stopped.
 * - Stopped: everything is ignored and the racer is held at zero.
 *
 * All commands are forwarded under one mutex, so the racer is never driven from two threads
 * at once (gamepad thread and camera/inference thread).
 */
class DriveArbiter : public GenericTalker<DriveCommands>
{
public:
    /** Source of a drive command. */
    enum Source
    {
        GAMEPAD = 0,
        MODEL   = 1
    };

    /**
     * Listener that tags commands with their source before passing them to the arbiter.
     */
    class Input : public GenericListener<DriveCommands>
    {
    public:
        Input(DriveArbiter& arbiter, const Source source) : mArbiter(arbiter), mSource(source) {}
        void update(const DriveCommands& driveCommands) override
        {
            mArbiter.onCommand(mSource, driveCommands);
        }
    private:
        DriveArbiter& mArbiter;
        const Source mSource;
    };

    /**
     *  @param modelTimeoutMs how long auto mode waits for a model command before stopping the racer.
     */
    explicit DriveArbiter(const int modelTimeoutMs = 300);

    /**
     * Stops the watchdog thread.
     */
    ~DriveArbiter();

    /**
     * Starts the watchdog thread.
     *  @return true if it was started.
     */
    bool start();

    /**
     * Stops the racer, ignores further commands, and stops the watchdog thread. Must not be called
     * from a talker callback (it joins the watchdog thread); use emergencyStop() there.
     */
    void stop();

    /**
     * Stops the racer and ignores further commands until setManual() is called. Safe to call from any thread.
     */
    void emergencyStop();

    /**
     * Selects manual (gamepad) or auto (model) driving. Stops the racer on every change, so the new source
     * starts from rest.
     *  @param manual true for gamepad driving, false for model driving.
     */
    void setManual(const bool manual);

    /**
     * Updates the dead-man button state.
     *  @param held true while the button is held.
     */
    void setDeadMan(const bool held);

    /** Input for gamepad drive commands. */
    Input& gamepadInput()
    {
        return mGamepadInput;
    }

    /** Input for model drive commands. */
    Input& modelInput()
    {
        return mModelInput;
    }

    /**
     * Watchdog loop.
     */
    void* watchdogBody();

private:
    /** Handles a command from one of the inputs. */
    void onCommand(const Source source, const DriveCommands& driveCommands);

    /** Sends a command to the racer. Must be called with mMutex held. */
    void send(const DriveCommands& driveCommands);

    /** @return the current CLOCK_MONOTONIC time in ms. */
    static long long nowMs();

    /** Thread entry point. */
    static void* watchdogEntry(void* instance);

    Input mGamepadInput;
    Input mModelInput;
    /** Guards everything below and serialises all commands sent to the racer. */
    pthread_mutex_t mMutex;
    bool mStopped;
    bool mManual;
    bool mDeadMan;
    /** Latest gamepad command, sent at takeover so the racer follows the stick immediately. */
    DriveCommands mLastGamepad;
    /** Time of the latest model command, or of the latest switch to model control (ms). */
    long long mLastModelMs;
    /** True after the watchdog stopped the racer, until the next model command. */
    bool mWatchdogFired;
    const int mModelTimeoutMs;
    std::atomic<bool> mRun;
    bool mThreadStarted;
    pthread_t mThread;
};
