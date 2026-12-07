// SPDX-License-Identifier: GPL-3.0-or-later
// Host-side tests for the pure PS4 decoder output-surface validator.
#include "../src/stream/ps4_video_decoder.hpp"
#include <cassert>
#include <cstddef>
#include <limits>

int main() {
 using opennow::video::ps4_detail::validOutputSurface;
 std::size_t bytes=0;
 // H.264 NV12: odd height uses ceil(height/2) chroma rows.
 assert(validOutputSurface(16,17,16,16,0,16u*17u+16u*9u,bytes));
 assert(bytes==16u*17u+16u*9u);
 // HEVC 10-bit: pitch reports 16-bit samples and pitchBytes reports byte stride.
 assert(validOutputSurface(1920,1080,2048,4096,0,4096u*1620u,bytes));
 assert(bytes==4096u*1620u);
 assert(validOutputSurface(1920,1080,2048,4096,0,4096u*1620u+4095u,bytes));
 assert(!validOutputSurface(1920,1080,2048,4096,0,4096u*1620u-1,bytes));
 assert(!validOutputSurface(16,16,16,16,1,1024,bytes));
 assert(!validOutputSurface(15,16,16,16,0,1024,bytes));
 assert(!validOutputSurface(16,15,16,16,0,1024,bytes));
 assert(!validOutputSurface(17,16,16,16,0,1024,bytes));
 assert(!validOutputSurface(16,16,16,0,0,1024,bytes));
 assert(!validOutputSurface(16,16,16,48,0,1024,bytes));
 assert(!validOutputSurface(std::numeric_limits<unsigned>::max(),
                            std::numeric_limits<unsigned>::max(),
                            std::numeric_limits<unsigned>::max(),
                            std::numeric_limits<unsigned>::max(),0,
                            std::numeric_limits<std::size_t>::max(),bytes));
 assert(bytes==0);
}
