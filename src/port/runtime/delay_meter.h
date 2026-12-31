#pragma once
// MW2_DELAY_METER=1: from the title's read of the pad to that read's picture on the screen, for every frame in which the view turns.
// The title's main thread reads the pad, then works out the view's angles (mouse_look.cpp); the draws carry the view's direction;
// so the frame that a pad read made is found by its view and not by counting frames, which run several deep between the threads.
#include <atomic>
#include <cstdint>
namespace gpu { struct RegisterFile; }
namespace delay_meter
{
    extern std::atomic<bool> g_on;
    inline bool On() { return g_on.load(std::memory_order_relaxed); }
    void Start();                                    // reads the switch
    void PadRead();                                  // the main thread's
    void View(float yaw, float pitch);               // the main thread's, the angles the pad read led to, degrees
    void Draw(const float* constants);               // the renderer's, a draw's vertex constants
    void Swap(uint64_t serial);                      // the renderer's: the frame whose draws came since the last is this picture
    void Presented(uint64_t serial);                 // the window's: handed to the driver
    void Flip(int64_t argument);                     // the console's: the driver handed it to the display
    void Blank(int64_t shown);                       // the console's: a refresh began, showing this flip
}
