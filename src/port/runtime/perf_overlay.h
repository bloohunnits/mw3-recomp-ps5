#pragma once
// MW2_SHOW_FPS=1: a box at the window's top left with the frame rate, where a
// frame's time goes, what is drawn, and a graph of the last 180 new frames,
// after the Tony Hawk ports' display. This file counts and makes the picture;
// the presenter lays it over the frame (gpu/vulkan/perf_overlay_draw.h). A
// line whose value is not known, or not current, is left out. The same numbers
// go to stderr every 2 s as a line starting "HUD ".
#include <atomic>
#include <chrono>
#include <cstdint>

namespace perf_overlay
{
    // The switch, read once. On, it also has the renderer's times kept
    // (report::KeepTimes) and the graphics chip's (gpu_time.cpp).
    bool On();
    void Set(bool on);   // from the graphics page, under a running title

    // What the ring consumer has waited in WAIT_REG_MEM, so far. Here and
    // inline, so the command processor needs nothing linked for it.
    inline std::atomic<uint64_t> g_ringWaitNs{ 0 };

    // From the delay meter, any thread; each line goes 5 s after its last call.
    // Milliseconds from the pad's read to the picture, and its three parts; a
    // negative total hides the line.
    void SetDelay(float total, float made, float done, float waiting);
    // The display's refreshes that showed the picture before again, of so many.
    void SetTv(unsigned repeats, unsigned blanks);

    // A frame the renderer finished, on its thread (report::Frame): the draws
    // so far, the thread's own time so far, whether it drew the world, and the
    // scene's share in percent (0 where it is never drawn smaller).
    void RendererFrame(uint64_t draws, uint64_t workNs, bool world, uint32_t percent);

    // All below on the presenter's thread alone, and only while On().

    // A new frame of the game is being shown: its image's width (the title's
    // frame times MW2_SCALE; 0 when unknown) and the swapchain's size.
    void NewFrame(uint32_t imageWidth, uint32_t tvWidth, uint32_t tvHeight);

    struct Picture
    {
        const uint8_t* pixels = nullptr;    // BGRA, straight alpha; null: nothing yet
        uint32_t width = 0, height = 0;     // the same for one window height
        uint32_t boxWidth = 0, boxHeight = 0;   // the part that is not clear, from the top left
        uint64_t version = 0;               // changes with the pixels
    };
    // For a window that tall, made again twice a second. The pixels stay until
    // the next call.
    Picture Current(uint32_t windowHeight);
}
