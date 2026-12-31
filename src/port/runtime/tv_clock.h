#pragma once
// MW2_LOW_DELAY: the title's vertical blank kept in step with the television's, so that a finished frame hardly waits.
//
// Left alone, the guest's blank is a 60.00 Hz timer beside a 59.94 Hz television: the title makes slightly more frames than are
// shown, they pile up in the swapchain until it is full, and each then waits two refreshes. Here the blank has the television's
// own period, and is moved by what the frames show: how long each lay finished before the refresh that showed it. While even the
// shortest of the last second's waits is longer than the margin, the blank comes a little later each time; once it is shorter, a
// little earlier. A late frame costs one repeated picture and leaves one frame waiting behind it, which hides the next late one;
// a second of calm drains it again the same way. Nothing in the title waits for anything it did not wait for before.
//
// "1": that. "2": a frame is also handed over as soon as it is drawn, where the title's drawing thread held it
// until the swap before it had been retired at a blank, about 10 ms; and the main thread, which that wait paced, begins its frame
// at the blank instead, with its read of the pad. "3" (the PS5's default): and the graphics chip is given the frame in pieces as
// they are recorded, and the margin is smaller. "0": nothing. "0:0,27:1,33:2" changes with the seconds since the start, to
// compare them in one run.
#include <chrono>
#include <cstdint>

namespace tv_clock
{
    using Time = std::chrono::steady_clock::time_point;
    void Flip(int64_t argument);     // a finished frame was handed to the television
    void Blank(int64_t shown);       // a refresh began, showing this one
    // When the guest's next blank is due, the last one having been due at `last`; false: the caller's own clock.
    bool Next(Time last, Time now, Time& next);
    // Level 2 is on, and the television is there.
    bool HandsOverAtOnce();
    // Level 3 is on: a frame's work goes to the graphics chip in pieces as it is recorded (renderer_frame.cpp, SendSoFar).
    bool SendsEarly();
    // The main thread's, before it reads the pad: until a blank has come that no frame began at yet. Not where one already has.
    void WaitForTurn();
    // The window's queue is longer than a frame although the title is in step: what a stall left behind may be let go.
    bool LetsGo();
}
