// SPDX-License-Identifier: GPL-3.0-or-later
// PBOX-NOW modification notice: 2026-12-05 — PS4 lower-bandwidth preset regression coverage.
// Build with -DOPENNOW_PS4=1; runtime capability probes below are controlled test doubles.
#include "ui/stream_draft.hpp"
#include <cassert>
#include <cstring>

#ifndef OPENNOW_PS4
#error "Build this PS4-specific test with -DOPENNOW_PS4=1"
#endif

namespace {
bool gpu=false, neo=false, hevc=false;
}
namespace opennow {
bool ps4GpuPresentation() noexcept {return gpu;}
bool ps4NeoMode() noexcept {return neo;}
bool ps4HevcAvailable() noexcept {return hevc;}
}

int main() {
    using namespace opennow;
    using namespace opennow::ui;
    auto keep=StreamSettings{};
    keep.audio_mode=audio::Mode::surround71;
    keep.controller_left_deadzone=12;keep.controller_right_deadzone=17;
    keep.vibration_intensity=35;keep.mouse_sensitivity=180;keep.persist_game_settings=false;
    for(bool gpuOn:{false,true})for(bool neoOn:{false,true})for(bool hevcOn:{false,true}) {
        gpu=gpuOn;neo=neoOn;hevc=hevcOn;
        for(auto profile:{StreamProfile::internet_weak,StreamProfile::internet_medium}) {
            const auto s=presetFor(profile,keep);
            assert(validateSettings(s)==SettingsError::none&&ps4WithinLimits(s));
            assert(settingsProblem(s,true)==nullptr);
            assert(s.width==1280&&s.height==720&&s.fps<=maxFps(s)&&sizeFits(s,1280,720));
            assert(s.mode==VideoMode::h264Software&&s.network==NetworkPolicy::adaptive&&!s.hdr());
            assert(s.audio_mode==keep.audio_mode&&s.controller_left_deadzone==12&&s.controller_right_deadzone==17);
            assert(s.vibration_intensity==35&&s.mouse_sensitivity==180&&!s.persist_game_settings);
        }
        // Keep existing platform limits: adding presets cannot qualify 4K or HDR on PS4.
        assert(!ps4WithinLimits(settingsFor(StreamProfile::native_4k120)));
        assert(!ps4WithinLimits(settingsFor(StreamProfile::native_hdr60)));
    }
    assert(std::strstr(profileLabel(StreamProfile::internet_weak),"5 MBPS"));
    assert(std::strstr(profileLabel(StreamProfile::internet_medium),"10 MBPS"));
    auto weak=settingsFor(StreamProfile::internet_weak);
    auto medium=settingsFor(StreamProfile::internet_medium);
    assert(stepCommon(medium,StreamRow::bitrate,-1).bitrate_kbps==5000);
    assert(stepCommon(weak,StreamRow::bitrate,1).bitrate_kbps==10000);
    assert(stepCommon(weak,StreamRow::bitrate,-1).bitrate_kbps==5000);
    assert(stepCommon(medium,StreamRow::bitrate,1).bitrate_kbps==20000);
    weak.bitrate_kbps=100000;
    assert(stepCommon(weak,StreamRow::bitrate,1).bitrate_kbps==100000);
    gpu=false;neo=false;hevc=false;
    assert(!ps4WithinLimits(settingsFor(StreamProfile::experimental)));
    assert(ps4WithinLimits(settingsFor(StreamProfile::compatibility)));
}
