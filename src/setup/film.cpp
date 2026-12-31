// See film.h. The file's layout: a head of 44 bytes, 12 bytes a sound track, then where each frame starts (its lowest bit: needs no other frame). GPL-3.0-or-later.
#include "film.h"
#include <algorithm>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>
extern "C" {
#include <libavcodec/avcodec.h>
}
static bool ReadAt(int fd, uint64_t at, void* to, size_t n) { for (auto p = static_cast<char*>(to); n;) { const ssize_t r = pread(fd, p, n, off_t(at)); if (r <= 0) return false; p += r; at += uint64_t(r); n -= size_t(r); } return true; }
void Film::Close() {
  auto c = static_cast<AVCodecContext*>(codec_); auto f = static_cast<AVFrame*>(frame_); auto p = static_cast<AVPacket*>(packet_);
  avcodec_free_context(&c); av_frame_free(&f); av_packet_free(&p); codec_ = frame_ = packet_ = nullptr; if (fd_ >= 0) close(fd_); fd_ = -1; frames = at = 0;
}
bool Film::Open(const std::string& file, uint64_t start, uint64_t size) {
  Close(); fd_ = open(file.c_str(), O_RDONLY); base_ = start; size_ = size; uint32_t h[11];
  if (fd_ < 0 || size < 64 || !ReadAt(fd_, base_, h, sizeof h) || memcmp(h, "BIK", 3)) { Close(); return false; }
  const uint32_t count = h[2], rate = h[7], per = h[8]; width = int(h[5]); height = int(h[6]); tracks_ = h[10];
  if (!count || count > 100000 || width < 16 || width > 1920 || height < 16 || height > 1088 || !rate || !per || tracks_ > 8 || 44 + tracks_ * 12 + (count + 1) * 4ull > size) { Close(); return false; }
  index_.resize(count + 1); if (!ReadAt(fd_, base_ + 44 + tracks_ * 12, index_.data(), index_.size() * 4)) { Close(); return false; } index_[count] = uint32_t(size) | 1;
  for (uint32_t i = 0; i < count; i++) if ((index_[i] & ~1u) > (index_[i + 1] & ~1u) || (index_[i + 1] & ~1u) > size) { Close(); return false; }
  const AVCodec* k = avcodec_find_decoder(AV_CODEC_ID_BINKVIDEO); AVCodecContext* c = k ? avcodec_alloc_context3(k) : nullptr; codec_ = c; frame_ = av_frame_alloc(); packet_ = av_packet_alloc(); if (!c || !frame_ || !packet_) { Close(); return false; }
  c->width = width; c->height = height; c->codec_tag = h[0]; c->thread_count = 1; c->extradata = static_cast<uint8_t*>(av_mallocz(4 + AV_INPUT_BUFFER_PADDING_SIZE)); if (!c->extradata) { Close(); return false; } memcpy(c->extradata, &h[9], 4); c->extradata_size = 4;
  if (avcodec_open2(c, k, nullptr) < 0) { Close(); return false; }
  frames = int(count); fps = double(rate) / per; at = 0; return true;
}
bool Film::Skip(int f) { if (!frames) return false; f = std::clamp(f, 0, frames - 1); while (f && !(index_[size_t(f)] & 1)) f--; at = f; avcodec_flush_buffers(static_cast<AVCodecContext*>(codec_)); return true; }
bool Film::Next(std::vector<uint32_t>& to) {
  if (at >= frames) return false; const uint64_t from = index_[size_t(at)] & ~1u; size_t n = (index_[size_t(at) + 1] & ~1u) - from; at++;
  auto c = static_cast<AVCodecContext*>(codec_); auto f = static_cast<AVFrame*>(frame_); auto p = static_cast<AVPacket*>(packet_);
  if (n) {
    data_.assign(n + AV_INPUT_BUFFER_PADDING_SIZE, 0); if (!ReadAt(fd_, base_ + from, data_.data(), n)) return false; const uint8_t* d = data_.data();
    for (uint32_t t = 0; t < tracks_; t++) { uint32_t z; if (n < 4) return false; memcpy(&z, d, 4); if (z > n - 4) return false; d += 4 + z; n -= 4 + z; }  // the sound comes first
    p->data = const_cast<uint8_t*>(d); p->size = int(n); if (n && avcodec_send_packet(c, p) < 0) return false; if (n && avcodec_receive_frame(c, f) < 0) return false;
  }
  if (!f->data[0]) return false; to.resize(size_t(width) * height);
  for (int y = 0; y < height; y++) {   // BT.601, 16 to 235
    const uint8_t *Y = f->data[0] + y * f->linesize[0], *U = f->data[1] + y / 2 * f->linesize[1], *V = f->data[2] + y / 2 * f->linesize[2]; uint32_t* o = &to[size_t(y) * width];
    for (int x = 0; x < width; x++) { const int l = (Y[x] - 16) * 298 + 128, u = U[x / 2] - 128, v = V[x / 2] - 128; const auto b = [](int k) { return uint32_t(std::clamp(k >> 8, 0, 255)); }; o[x] = 0xff000000u | b(l + 516 * u) << 16 | b(l - 100 * u - 208 * v) << 8 | b(l + 409 * v); }
  }
  return true;
}
