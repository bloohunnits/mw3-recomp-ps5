#pragma once
#include <cstdint>
#include <string>
#include <vector>
// A Bink film of the player's own disc, read a frame at a time. Decoded by FFmpeg's Bink decoder (LGPL-2.1-or-later). GPL-3.0-or-later.
class Film {
 public:
  ~Film() { Close(); }
  bool Open(const std::string& file, uint64_t at, uint64_t size);  // the film is size bytes of file, from at
  void Close();
  bool Next(std::vector<uint32_t>& to);                            // the next picture, 0xffBBGGRR; false at the end or if it can't be read
  bool Skip(int frame);                                            // goes on from the last frame before `frame` that needs no other
  int width = 0, height = 0, frames = 0, at = 0; double fps = 30;
 private:
  int fd_ = -1; uint64_t base_ = 0, size_ = 0; std::vector<uint32_t> index_; std::vector<uint8_t> data_; uint32_t tracks_ = 0; void *codec_ = nullptr, *frame_ = nullptr, *packet_ = nullptr;
};
