// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../settings_file.hpp"
#include "tv_ui.hpp"
#include <optional>

namespace opennow::ui {
struct StreamStore {
    using Available=bool (*)(const StreamSettings&) noexcept;
    settingsFile::Saved saved;
    StreamSettings best, defaults;
    SettingsInfo info;
    bool artworkSaved=true;
    bool artworkPending=false, pendingArtwork=true;
    unsigned artworkRetryDelay=0;
    void load(const char* path,const StreamSettings& fallback,bool artwork,Available available) noexcept {
        best=fallback;info={};
        const auto status=settingsFile::load(path,saved);
        info.loadCorrupt=status==settingsFile::Status::corrupt;
        info.loadUnreadable=status==settingsFile::Status::unreadable;
        if(status!=settingsFile::Status::loaded)saved={false,best,artwork};
        info.saved=saved.hasSettings;
        info.savedUnavailable=saved.hasSettings&&!available(saved.settings);
        defaults=saved.hasSettings&&!info.savedUnavailable?saved.settings:best;
        artworkSaved=saved.artworkCache;
        artworkPending=false;artworkRetryDelay=0;
        info.revision=1;
    }
    bool accept(const StreamSettings& s,Available available) const noexcept {return validateSettings(s)==SettingsError::none&&available(s);}
    void save(const char* path,const StreamSettings& s,Available available) noexcept {
        if(!accept(s,available))return;
        auto next=saved;next.hasSettings=true;next.settings=s;
        info.saveError=settingsFile::save(path,next);
        if(info.saveError)return;
        saved=next;defaults=s;++info.revision;
        info.saved=true;info.savedUnavailable=info.loadCorrupt=info.loadUnreadable=false;
    }
    void reset(const char* path) noexcept {
        auto next=saved;next.hasSettings=false;next.settings=best;
        info.saveError=settingsFile::save(path,next);
        if(info.saveError)return;
        saved=next;defaults=best;++info.revision;
        info.saved=info.savedUnavailable=info.loadCorrupt=info.loadUnreadable=false;
    }
    void setLanguage(const char* path,settingsFile::Language language) noexcept {
        if(saved.language==language)return;
        auto next=saved;next.language=language;
        info.saveError=settingsFile::save(path,next);
        if(info.saveError)return;
        saved=next;
    }
    void updateNotifications(const char* path,bool wanted) noexcept {
        if(saved.updateNotifications==wanted)return;
        auto next=saved;next.updateNotifications=wanted;
        info.saveError=settingsFile::save(path,next);
        if(info.saveError)return;
        saved=next;
    }
    void artwork(const char* path,bool wanted) noexcept {
        if(wanted==artworkSaved){artworkPending=false;artworkRetryDelay=0;return;}
        if(!artworkPending||pendingArtwork!=wanted){artworkPending=true;pendingArtwork=wanted;artworkRetryDelay=0;}
        else if(artworkRetryDelay){--artworkRetryDelay;return;}
        auto next=saved;next.artworkCache=wanted;
        info.cacheSaveError=settingsFile::save(path,next);
        if(!info.cacheSaveError){saved=next;artworkSaved=wanted;artworkPending=false;artworkRetryDelay=0;}
        else artworkRetryDelay=63;
    }
    int region(const char* path,const char* name) noexcept {
        if(!validRegionName(name))return EINVAL;
        auto next=saved;
        std::snprintf(next.region,sizeof(next.region),"%s",name);
        const int error=settingsFile::save(path,next);
        if(!error)saved=next;
        return error;
    }
    std::optional<StreamSettings> launch(bool requested,const StreamSettings& s,Available available) const noexcept {
        if(!requested)return defaults;
        if(!accept(s,available))return std::nullopt;
        return s;
    }
};
}
