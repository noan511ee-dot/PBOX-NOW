// SPDX-License-Identifier: GPL-3.0-or-later
#include "menu_audio.hpp"
#ifdef OPENNOW_PS4
#include "../app_storage.h"
#include "../stream/audio_output.hpp"
#include <opus/opus.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>

extern "C" {
int scePthreadCreate(void**,const void*,void*(*)(void*),void*,const char*);
int scePthreadJoin(void*,void**);
void* scePthreadSelf();
int scePthreadSetprio(void*,int);
int sceKernelUsleep(unsigned);
}

namespace {
class MenuAudio {
public:
    ~MenuAudio(){pause();}
    void resume() noexcept {
        if(active_.load(std::memory_order_acquire))return;
        const std::lock_guard<std::mutex> guard(lifecycle_);
        if(active_.load(std::memory_order_acquire))return;
        const char* trackPath=opennow_app_file("assets/audio/interface.pboxopus");
        const char* effectPath=opennow_app_file("assets/audio/navigation.pcm");
        if(!*trackPath||!*effectPath)return;
        track_=std::fopen(trackPath,"rb");
        if(!track_)return;
        std::uint8_t header[28];
        static constexpr std::uint8_t magic[8]={'P','B','O','X','O','P','1',0};
        if(std::fread(header,1,sizeof(header),track_)!=sizeof(header)||std::memcmp(header,magic,sizeof(magic))!=0){closeTrack();return;}
        const unsigned rate=le32(header+8),channels=le32(header+12);
        preSkip_=le32(header+16);trackFrames_=le32(header+20);packetCount_=le32(header+24);
        if(rate!=48000||channels!=2||!trackFrames_||!packetCount_||preSkip_>=5760){closeTrack();return;}
        int error=OPUS_OK;
        decoder_=opus_decoder_create(48000,2,&error);
        if(!decoder_||error!=OPUS_OK){closeTrack();return;}
        effect_=std::fopen(effectPath,"rb");
        if(!effect_||std::fseek(effect_,0,SEEK_END)!=0){closeFiles();return;}
        const long effectBytes=std::ftell(effect_);
        if(effectBytes<=0||(effectBytes%(2*int(sizeof(std::int16_t))))!=0||std::fseek(effect_,0,SEEK_SET)!=0){closeFiles();return;}
        effectFrames_=static_cast<unsigned>(effectBytes/(2*int(sizeof(std::int16_t))));
        effectPcm_=static_cast<std::int16_t*>(std::malloc(static_cast<std::size_t>(effectBytes)));
        if(!effectPcm_||std::fread(effectPcm_,1,static_cast<std::size_t>(effectBytes),effect_)!=static_cast<std::size_t>(effectBytes)){closeFiles();return;}
        std::fclose(effect_);effect_=nullptr;
        if(!output_.open(2)){closeFiles();return;}
        packetIndex_=playedFrames_=decodedAt_=decodedEnd_=effectAt_=0;
        firstPacket_=true;navPending_.store(false,std::memory_order_release);
        running_.store(true,std::memory_order_release);
        if(scePthreadCreate(&thread_,nullptr,threadEntry,this,"pbox-menu-audio")!=0){running_=false;output_.close();closeFiles();return;}
        active_.store(true,std::memory_order_release);
    }
    void pause() noexcept {
        const std::lock_guard<std::mutex> guard(lifecycle_);
        if(!active_.load(std::memory_order_acquire))return;
        running_.store(false,std::memory_order_release);
        scePthreadJoin(thread_,nullptr);thread_=nullptr;
        output_.close();closeFiles();active_.store(false,std::memory_order_release);navPending_=false;
    }
    void navigation() noexcept {
        if(active_.load(std::memory_order_acquire))navPending_.store(true,std::memory_order_release);
    }
private:
    static unsigned le32(const std::uint8_t* p) noexcept {
        return unsigned(p[0])|(unsigned(p[1])<<8)|(unsigned(p[2])<<16)|(unsigned(p[3])<<24);
    }
    static void* threadEntry(void* self) noexcept {
        scePthreadSetprio(scePthreadSelf(),400);
        static_cast<MenuAudio*>(self)->run();
        return nullptr;
    }
    void closeTrack() noexcept {if(track_){std::fclose(track_);track_=nullptr;}}
    void closeFiles() noexcept {
        closeTrack();if(effect_){std::fclose(effect_);effect_=nullptr;}
        if(decoder_){opus_decoder_destroy(decoder_);decoder_=nullptr;}
        std::free(effectPcm_);effectPcm_=nullptr;effectFrames_=0;
    }
    void resetLoop() noexcept {
        if(std::fseek(track_,28,SEEK_SET)!=0){running_=false;return;}
        packetIndex_=playedFrames_=0;decodedAt_=decodedEnd_=0;firstPacket_=true;
        opus_decoder_ctl(decoder_,OPUS_RESET_STATE);
    }
    bool decodePacket() noexcept {
        if(playedFrames_>=trackFrames_||packetIndex_>=packetCount_)resetLoop();
        if(!running_)return false;
        std::uint8_t lengthBytes[2];
        if(std::fread(lengthBytes,1,2,track_)!=2){running_=false;return false;}
        const unsigned bytes=unsigned(lengthBytes[0])|(unsigned(lengthBytes[1])<<8);
        if(!bytes||bytes>packet_.size()||std::fread(packet_.data(),1,bytes,track_)!=bytes){running_=false;return false;}
        ++packetIndex_;
        const int frames=opus_decode(decoder_,packet_.data(),static_cast<opus_int32>(bytes),decoded_.data(),5760,0);
        if(frames<=0){running_=false;return false;}
        decodedAt_=firstPacket_?std::min(preSkip_,static_cast<unsigned>(frames)):0;
        firstPacket_=false;
        const unsigned available=static_cast<unsigned>(frames)-decodedAt_;
        const std::uint64_t remaining=trackFrames_-playedFrames_;
        decodedEnd_=decodedAt_+static_cast<unsigned>(std::min<std::uint64_t>(available,remaining));
        return decodedEnd_>decodedAt_;
    }
    void run() noexcept {
        alignas(64) std::int16_t block[256*2];
        while(running_.load(std::memory_order_acquire)){
            std::fill_n(block,256*2,0);
            for(unsigned frame=0;frame<256;++frame){
                if(decodedAt_>=decodedEnd_&&!decodePacket())break;
                for(unsigned ch=0;ch<2;++ch)block[frame*2+ch]=decoded_[decodedAt_*2+ch];
                ++decodedAt_;++playedFrames_;
            }
            if(effectAt_>=effectFrames_&&navPending_.exchange(false,std::memory_order_acq_rel))effectAt_=0;
            for(unsigned frame=0;frame<256;++frame){
                for(unsigned ch=0;ch<2;++ch){
                    int sample=block[frame*2+ch];
                    if(effectAt_<effectFrames_){sample+=effectPcm_[effectAt_*2+ch];if(ch==1)++effectAt_;}
                    block[frame*2+ch]=static_cast<std::int16_t>(std::clamp(sample,-32768,32767));
                }
            }
            if(output_.write(block)<0)sceKernelUsleep(5000);
        }
    }

    std::mutex lifecycle_;
    opennow::audio::Output output_;
    std::atomic<bool> running_{false},navPending_{false};
    std::atomic<bool> active_{false};
    bool firstPacket_=true;
    void* thread_=nullptr;
    FILE* track_=nullptr;FILE* effect_=nullptr;OpusDecoder* decoder_=nullptr;
    std::int16_t* effectPcm_=nullptr;
    std::array<std::uint8_t,65536> packet_{};
    std::array<std::int16_t,5760*2> decoded_{};
    unsigned preSkip_=0,trackFrames_=0,packetCount_=0,packetIndex_=0,playedFrames_=0;
    unsigned decodedAt_=0,decodedEnd_=0,effectFrames_=0,effectAt_=0;
};
MenuAudio player;
}

extern "C" void opennow_menu_audio_resume() noexcept {player.resume();}
extern "C" void opennow_menu_audio_pause() noexcept {player.pause();}
extern "C" void opennow_menu_audio_navigation() noexcept {player.navigation();}
#endif
