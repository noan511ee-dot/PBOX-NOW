// SPDX-License-Identifier: GPL-3.0-or-later
// PBOX-NOW fork changes: 2026-12-05 (application branding).
#include "demo_renderer.hpp"
#include "gfn.hpp"
#include "app_storage.h"
#include "profiles.hpp"
#include "settings_file.hpp"
#include "session_file.hpp"
#include "ui/stream_store.hpp"
#include "http.hpp"
#include "random.hpp"
#include "cloud.hpp"
#include "forwarder/launch_args.hpp"
#ifndef OPENNOW_HOST_PREVIEW
#include "forwarder/forwarder.hpp"
#endif
#include "catalog_search.hpp"
#include "input/input_queue.hpp"
#include "input/menu_input_repeat.hpp"
#ifdef OPENNOW_PS4
#include "platform/ps4/ps4_hid.hpp"
#include "audio/menu_audio.hpp"
#include <string>
#endif
#include "input/stream_keyboard.hpp"
#include "input/touch_mouse.hpp"
#include "input/launcher_mouse.hpp"
#include "input/rumble_output.hpp"
#include "ui/tv_ui.hpp"
#include "ui/artwork.hpp"
#include "stream/native/gpu_presenter.hpp"
#include "version.hpp"
#include "vendor/cJSON.h"
#ifndef OPENNOW_HOST_PREVIEW
#include "stream/stream.hpp"
#endif
#ifdef OPENNOW_PS4
#include "stream/ps4_gpu_presenter.hpp"
#endif
#include "vendor/qrcodegen.h"
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <new>
#include <pthread.h>
#include <string>
#include <sys/stat.h>
#include <string_view>
#include <iterator>
#include <memory>
#include <unordered_set>
#include <vector>
extern "C" {
#include "platform/ps5-pad.h"
int sceUserServiceGetInitialUser(int*);
int sceNetInit();
#ifdef OPENNOW_PS4
int sceSysmoduleLoadModuleInternal(unsigned id);
int sceSystemServiceParamGetInt(int id,int* value);
#endif
int sceKernelUsleep(unsigned);
unsigned long long sceKernelGetProcessTime();
int sceSystemServiceLoadExec(const char*,const char**);
#ifdef OPENNOW_PS4
int scePthreadJoin(void*,void**);
int scePadClose(int);
int scePthreadCreate(void**,const void*,void* (*)(void*),void*,const char*);
int scePthreadAttrInit(void**);
void* scePthreadSelf();
int scePthreadSetprio(void*,int);
int scePthreadAttrSetstacksize(void**,std::size_t);
int scePthreadAttrDestroy(void**);
#endif
}
#ifdef OPENNOW_HOST_PREVIEW
bool previewPad=false;
unsigned previewButtons=0;
unsigned long long previewTimeUs=1000000;
#endif
namespace {
using opennow::State;
using opennow::CloudState;
using opennow::CatalogSource;
using opennow::StreamProfile;
using opennow::ui::Section;
using opennow::ui::Screen;
using opennow::ui::SettingsPane;
using ps5::demo::Canvas;
constexpr Section navigationOrder[]={Section::recent,Section::library,Section::browse,Section::settings,Section::accounts};
Section adjacentSection(Section current,int direction) noexcept {
    int index=0;
    for(unsigned i=0;i<std::size(navigationOrder);++i)if(navigationOrder[i]==current){index=static_cast<int>(i);break;}
    index=std::clamp(index+direction,0,static_cast<int>(std::size(navigationOrder))-1);
    return navigationOrder[index];
}
opennow::View published;
opennow::CloudView publishedCloud;
opennow::CloudView publishedLibrary;
// Recent tab: always a loaded "catalog" (empty or not); the worker updates it on each launch.
opennow::CloudView publishedRecent;
bool recentIsFallback=false; // Filled from the owned library until this profile has real launch history.
// Home shelves: favorites is rebuilt from the merged library whenever the user toggles one.
opennow::CloudView publishedFavorites;
// The worker appends every fetched catalog page into these views; published* stay the
// UI-visible copies, guarded by viewMutex.
opennow::CloudView fullLibrary,fullBrowse;
bool fullLibraryReady=false,fullBrowseReady=false;
struct CatalogFetch {bool active=false;opennow::CatalogSource source=opennow::CatalogSource::library;unsigned page=0;};
CatalogFetch catalogFetch;
std::vector<std::string> favoriteIds;
unsigned homeRow=0,homeColumns[4]{};
bool homeReturn=false;
// After the intro, ignore a held launch button until it is released, so the profile
// screen cannot select an account by accident.
bool profilesInputGate=true;
PS5_PadData publishedPad{};
#ifndef OPENNOW_HOST_PREVIEW
opennow::Media media;
#endif
bool publishedStream=false;
bool publishedInputReady=false;
bool publishedSession=false;
bool publishedStreamFailure=false;
#ifdef OPENNOW_PS4
bool publishedUnplayable=false;   // the held session's profile is beyond this PS4 (failure screen)
bool publishedHevcFallback=false; // this launch asked for HEVC, but the Pro's decoder didn't open: H.264
// Japan/Asia: Circle confirms. The menus swap Cross and Circle; the game gets the real buttons.
bool circleConfirms=false;
bool workerStarted=false;         // false: nothing takes commands (no network module, or no thread)
#endif
opennow::RumbleNotice publishedRumble{};
std::uint64_t publishedStreamGeneration=0;
opennow::StreamSettings publishedDefaults{};
opennow::StreamSettings publishedLaunch{};
std::atomic_bool artworkWanted{true};
std::atomic_bool languageArabic{false};
pthread_mutex_t viewMutex=PTHREAD_MUTEX_INITIALIZER;
bool languageSaveRequested=false;
opennow::settingsFile::Language languageRequest=opennow::settingsFile::Language::english;
std::atomic_bool updateNotificationsWanted{true};
std::atomic_bool updateCheckDone{false};
bool updateAvailable=false,updateNoticeDismissed=false;
char updateVersion[48]{},updateNotes[768]{},updateUrl[256]{};
#ifdef OPENNOW_PS4
void* updateThreadHandle=nullptr;
#else
pthread_t updateThreadHandle{};
bool updateThreadJoinable=false;
#endif
std::atomic_bool updateThreadStarted{false};
inline void wakeWorker() noexcept;
void setLanguage(bool arabic) noexcept {
    const bool previous=languageArabic.load();
    languageArabic.store(arabic);
#ifdef OPENNOW_PS4
    if(workerStarted) {
        pthread_mutex_lock(&viewMutex);
        languageRequest=arabic?opennow::settingsFile::Language::arabic:opennow::settingsFile::Language::english;
        languageSaveRequested=true;
        pthread_mutex_unlock(&viewMutex);
        wakeWorker();
        return;
    }
#endif
    opennow::settingsFile::Saved saved;
    auto status=opennow::settingsFile::load(OPENNOW_SETTINGS_PATH,saved);
    if(status!=opennow::settingsFile::Status::loaded) {
        // A first launch, or an older v1-v5 record, always starts in English.
        // Keep the language choice usable even before the streaming settings exist.
        saved=opennow::settingsFile::Saved{};
        saved.hasSettings=false; saved.settings=publishedDefaults; saved.artworkCache=artworkWanted.load();
        saved.language=opennow::settingsFile::Language::english;
    }
    saved.language=arabic?opennow::settingsFile::Language::arabic:opennow::settingsFile::Language::english;
    if(opennow::settingsFile::save(OPENNOW_SETTINGS_PATH,saved)!=0)languageArabic.store(previous);
}
opennow::ui::SettingsInfo publishedSettings;
opennow::ui::AudioInfo publishedAudio;
opennow::NetworkView publishedNetwork;
constexpr unsigned audioCapacity=2;
// Worker wake-up: the UI signals a fresh pad/input snapshot (or a command) so the worker sends it
// at once instead of on its next fixed poll tick. The timeout keeps the old cadence as a floor.
pthread_mutex_t workerWakeMutex=PTHREAD_MUTEX_INITIALIZER;
pthread_cond_t workerWake=PTHREAD_COND_INITIALIZER;
bool workerWakePending=false;
inline void wakeWorker() noexcept {
    pthread_mutex_lock(&workerWakeMutex);workerWakePending=true;pthread_mutex_unlock(&workerWakeMutex);
    pthread_cond_signal(&workerWake);
}
inline void workerSleep(unsigned us) noexcept {
    timespec until{};
    if(clock_gettime(CLOCK_REALTIME,&until)){sceKernelUsleep(us);return;}
    until.tv_sec+=us/1000000;until.tv_nsec+=static_cast<long>(us%1000000)*1000;
    if(until.tv_nsec>=1000000000){++until.tv_sec;until.tv_nsec-=1000000000;}
    pthread_mutex_lock(&workerWakeMutex);
    int waited=0;
    while(!workerWakePending&&!waited)waited=pthread_cond_timedwait(&workerWake,&workerWakeMutex,&until);
    workerWakePending=false;
    pthread_mutex_unlock(&workerWakeMutex);
    if(waited&&waited!=ETIMEDOUT) {
        // The timed wait returned early with neither a signal nor a timeout. Sleeping the
        // full interval again here used to double the worker's wake-up latency on every
        // such call; sleep only whatever is left of the original interval instead.
        timespec now{};
        if(!clock_gettime(CLOCK_REALTIME,&now)) {
            const long long remainingNs=(static_cast<long long>(until.tv_sec)-now.tv_sec)*1000000000LL+
                                         (static_cast<long long>(until.tv_nsec)-now.tv_nsec);
            if(remainingNs>0)sceKernelUsleep(static_cast<unsigned>(std::min<long long>(remainingNs/1000,us)));
        } else sceKernelUsleep(us);
    }
}
std::atomic_int command{0};
opennow::Http* activeHttp=nullptr; // Set before UI loop; lifetime is the process.
opennow::art::Cache* artCache=nullptr;
int storageError=0;
int pad=-1;
unsigned lastButtons=0;
opennow::CatalogSearch searchInput;
opennow::InputQueue inputQueue;
opennow::StreamKeyboard keyboard;
opennow::TouchMouse touchMouse;
opennow::LauncherMouse launcher;
unsigned sentMouse=0;
unsigned suppressed=0;
bool backHeld=false;
bool padConnected=false;
char pendingSearch[128]{};
char shownSearch[128]{};
// source: 0 Store, 1 Library, 2 Recent (launched from `game`, not by index: the list reorders on launch).
struct Request { int index=-1; int source=-1; int direction=1; bool hasSettings=false,updateNotifications=true; opennow::StreamSettings settings{}; char region[opennow::regionNameSize]{}; unsigned regionRequest=0; opennow::Game game{}; char profileId[33]{}; };
Request pendingRequest;
char pendingRegion[opennow::regionNameSize]{};
bool regionPending=false;
unsigned regionSequence=0;
unsigned supersededRegion=0; // Protected by viewMutex, like the command payload.
struct Browser { unsigned focus=0; unsigned revision=~0U; int target=0; int pending=-1; char id[96]{}; };
Browser browsers[3]; // Library, Store, Recent
Section section=Section::library;
bool detailOpen=false;
Section detailSection=Section::library;
unsigned detailChoice=0;
SettingsPane settingsPane=SettingsPane::stream;
bool settingsContent=false;
unsigned settingsRow=0;
const char* detailAction=nullptr;
opennow::ui::HomeTile publishedTile;
opennow::Game tileGame;
std::atomic_bool tileCancel{false};
std::atomic_bool tileRunning{false};
bool confirmSignOut=false;
opennow::StreamSettings draft{};
profiles::Store* profileStore=nullptr;
opennow::ui::ProfileCard profileCards[16]{};
unsigned profileCount=0,profileSelected=0,profileMode=0,profileOption=0,profileKey=0;
bool welcomePending=false; // shows the Telegram support splash right after a profile is picked
char welcomeProfileId[33]{}; // which profile it was armed for, so dismissing marks the right one seen
#ifdef OPENNOW_HOST_PREVIEW
std::atomic_bool profileChooser{false};
std::atomic_bool startupIntro{false};
#else
std::atomic_bool profileChooser{true};
std::atomic_bool startupIntro{true};
#endif
std::uint64_t startupIntroLeaveUs=0;       // set by the press that leaves the start screen
bool startupIntroReleasePending=false;
constexpr std::uint64_t startupLeaveUs=650000;
bool profilePowerFocus=false;              // the close button under the user picker
std::uint64_t profilePinDueUs=0;           // lets the fourth star show before the passcode is checked
char profilePin[5]{},profileMessage[128]{};
char activeProfileId[33]{};
unsigned profileReturnMode=0;
void refreshProfileCards() noexcept {
    if(!profileStore)return;
    std::vector<profiles::Entry> entries;
    if(!profileStore->list(entries)){profileCount=0;std::snprintf(profileMessage,sizeof(profileMessage),"Profiles could not be read");return;}
    profileCount=std::min<unsigned>(static_cast<unsigned>(entries.size()),16);
    for(unsigned i=0;i<profileCount;++i){std::snprintf(profileCards[i].id,sizeof(profileCards[i].id),"%s",entries[i].id.c_str());std::snprintf(profileCards[i].name,sizeof(profileCards[i].name),"%s",entries[i].name.c_str());profileCards[i].hasPin=entries[i].hasPin;}
    if(profileSelected>profileCount)profileSelected=profileCount;
}
int initializeProfiles() noexcept {
    profileStore=new(std::nothrow) profiles::Store(std::string(OPENNOW_SANDBOX_STORAGE_ROOT)+"/profiles");
    if(!profileStore)return ENOMEM;
    std::vector<profiles::Entry> entries;
    if(!profileStore->list(entries))return EIO;
    if(entries.empty()) {
        char legacy[5][320]{};
        constexpr const char* names[]={"account.bin","settings.bin","session.bin","recent.bin","favorites.bin"};
        bool hasLegacy=false;
        for(unsigned i=0;i<5;++i){std::snprintf(legacy[i],sizeof(legacy[i]),"%s/%s",opennow_storage_root(),names[i]);struct stat st{};if(::lstat(legacy[i],&st)==0){if(!S_ISREG(st.st_mode)||S_ISLNK(st.st_mode))return EIO;hasLegacy=true;}else if(errno!=ENOENT)return EIO;}
        // Do not invent a profile on a clean install. An old single-account install is
        // migrated only when there is actual legacy data to preserve.
        if(!hasLegacy)return 0;
        std::string id;
        if(!profileStore->create("New User","",id))return EIO;
        opennow_set_active_profile(id.c_str());
        for(unsigned i=0;i<5;++i) {
            struct stat st{};
            if(::lstat(legacy[i],&st)!=0)continue;
            if(!S_ISREG(st.st_mode)||S_ISLNK(st.st_mode))return EIO;
            FILE* in=std::fopen(legacy[i],"rb");FILE* out=std::fopen(opennow_storage_file(names[i]),"wb");
            if(!in||!out){if(in)std::fclose(in);if(out)std::fclose(out);return EIO;}
            unsigned char buffer[4096];bool ok=true;
            for(;;){const std::size_t n=std::fread(buffer,1,sizeof(buffer),in);if(n&&std::fwrite(buffer,1,n,out)!=n){ok=false;break;}if(n<sizeof(buffer)){if(std::ferror(in))ok=false;break;}}
            if(std::fclose(in)!=0)ok=false;
            if(std::fclose(out)!=0)ok=false;
            if(!ok)return EIO;
        }
    }
    refreshProfileCards();
    if(profileCount){
        std::string last;
        if(profileStore->lastSelection(last))for(unsigned i=0;i<profileCount;++i)if(last==profileCards[i].id){profileSelected=i;break;}
    }
    return 0;
}
// ---- Favorites ---------------------------------------------------------------------------
// favorites.bin is one of the files app_paths.c redirects into the selected profile
// directory (the old "favorites.txt" name resolved to an empty path, so nothing saved).
std::string favoritesPath() { return std::string(opennow_storage_file("favorites.bin")); }
bool isFavoriteId(const char* id) {
    if(!id||!*id)return false;
    for(const auto& entry:favoriteIds)if(entry==id)return true;
    return false;
}
void markFavorites(opennow::CloudView& view) {
    bool changed=false;
    for(unsigned i=0;i<view.count;++i) {
        const bool favorite=isFavoriteId(view.games[i].id);
        if(view.games[i].favorite!=favorite){view.games[i].favorite=favorite;changed=true;}
    }
    if(changed)++view.generation;
}
void rebuildFavoritesLocked() {
    const unsigned revision=publishedFavorites.revision;
    publishedFavorites.clear();
    publishedFavorites.state=CloudState::catalog;
    // A favorite may come from the owned library or from the full Games catalog.
    for(const auto* list:{&publishedLibrary,&publishedCloud})
        for(unsigned i=0;i<list->count&&publishedFavorites.count<opennow::catalogMaxGames;++i) {
            const auto& game=list->games[i];
            if(!isFavoriteId(game.id))continue;
            bool seen=false;
            for(unsigned j=0;j<publishedFavorites.count;++j)
                if(!std::strcmp(publishedFavorites.games[j].id,game.id)){seen=true;break;}
            if(!seen)publishedFavorites.games[publishedFavorites.count++]=game;
        }
    publishedFavorites.revision=revision+1;
    std::snprintf(publishedFavorites.message,sizeof(publishedFavorites.message),"%u favorites",publishedFavorites.count);
}
void loadFavorites() {
    std::vector<std::string> loaded;
    if(FILE* file=std::fopen(favoritesPath().c_str(),"rb")) {
        char line[128];
        while(std::fgets(line,sizeof(line),file)) {
            line[std::strcspn(line,"\r\n")]=0;
            if(*line&&std::strlen(line)<96&&std::find(loaded.begin(),loaded.end(),line)==loaded.end())
                loaded.emplace_back(line);
        }
        std::fclose(file);
    }
    pthread_mutex_lock(&viewMutex);
    favoriteIds.swap(loaded);
    markFavorites(publishedLibrary);markFavorites(publishedCloud);markFavorites(publishedRecent);
    rebuildFavoritesLocked();
    pthread_mutex_unlock(&viewMutex);
}
void saveFavorites() {
    const std::string path=favoritesPath(),temporary=path+".tmp";
    FILE* file=std::fopen(temporary.c_str(),"wb");
    if(!file)return;
    bool ok=true;
    for(const auto& id:favoriteIds)if(std::fprintf(file,"%s\n",id.c_str())<0){ok=false;break;}
    if(std::fclose(file)!=0)ok=false;
    if(ok)std::rename(temporary.c_str(),path.c_str());
    else std::remove(temporary.c_str());
}
void toggleFavorite(const opennow::Game& game) {
    if(!*game.id)return;
    pthread_mutex_lock(&viewMutex);
    auto it=std::find(favoriteIds.begin(),favoriteIds.end(),game.id);
    if(it==favoriteIds.end())favoriteIds.emplace_back(game.id);else favoriteIds.erase(it);
    saveFavorites();
    markFavorites(publishedLibrary);markFavorites(publishedCloud);markFavorites(publishedRecent);
    rebuildFavoritesLocked();
    pthread_mutex_unlock(&viewMutex);
}
#ifdef OPENNOW_PS4
enum class ImeTarget { none, search, game, profileName };
ImeTarget imeTarget=ImeTarget::none;
std::string pendingTyping;     // PS4 keyboard text, sent to the game as key taps as the queue allows
// A character as a tap on the on-screen keyboard's US layout (false: no such key).
bool typedStroke(char ch,opennow::KeyStroke& stroke) noexcept {
    using K=opennow::StreamKeyboard;
    if(ch==' '){const auto& k=K::keys[K::spaceKey];stroke={k.vk,k.scan,0};return true;}
    for(const auto& k:K::keys) {
        if(k.action!=K::Action::type||!k.vk)continue;
        if(k.label[0]==ch&&!k.label[1]){stroke={k.vk,k.scan,0};return true;}
        if(k.shifted[0]==ch&&!k.shifted[1]){stroke={k.vk,k.scan,opennow::modifierShift};return true;}
    }
    return false;
}
#endif
#ifdef OPENNOW_PS4
// Settings apply as soon as they change: the screen thread hands a valid draft to the worker,
// which saves it and publishes it as the new default. Guarded by viewMutex.
bool saveRequested=false;opennow::StreamSettings saveRequest{},lastAutoSave{};
#endif
opennow::StreamSettings proposal{};
unsigned draftRevision=0;
unsigned adjusted=0;
opennow::ui::NumberEdit numberEdit;
bool confirmClear=false;
bool confirmFixed=false;
Request lastLaunch;
bool hasLastLaunch=false;
unsigned artFrame=0;
opennow::forwarder::LaunchArgs launchArgs;
std::atomic_bool forwardLaunchMode{false};

#ifdef OPENNOW_HOST_PREVIEW
bool previewVideo=false;
struct PreviewPress {unsigned frame,buttons;};
PreviewPress previewScript[512];
unsigned previewPresses=0,previewHz=60;
void previewStep(unsigned frame) noexcept {
    previewTimeUs=1000000ULL+1000000ULL*frame/previewHz;
    previewButtons=0;
    for(unsigned i=0;i<previewPresses;++i)if(previewScript[i].frame==frame)previewButtons|=previewScript[i].buttons;
}
void parsePreviewScript(const char* script) noexcept {
    const struct {const char* name;unsigned bit;} names[]={{"left",PS5_PAD_BUTTON_LEFT},{"right",PS5_PAD_BUTTON_RIGHT},
        {"up",PS5_PAD_BUTTON_UP},{"down",PS5_PAD_BUTTON_DOWN},{"cross",PS5_PAD_BUTTON_CROSS},{"circle",PS5_PAD_BUTTON_CIRCLE},
        {"square",PS5_PAD_BUTTON_SQUARE},{"triangle",PS5_PAD_BUTTON_TRIANGLE},{"l1",PS5_PAD_BUTTON_L1},{"r1",PS5_PAD_BUTTON_R1}};
    for(const char* p=script;p&&*p&&previewPresses<std::size(previewScript);) {
        char* end=nullptr;
        const unsigned long frame=std::strtoul(p,&end,10);
        if(end==p||*end!=':')return;
        p=end+1;
        const std::size_t length=std::strcspn(p," ,");
        for(const auto& n:names)if(std::strlen(n.name)==length&&std::strncmp(n.name,p,length)==0)
            previewScript[previewPresses++]={static_cast<unsigned>(frame),n.bit};
        p+=length;
        while(*p==' '||*p==',')++p;
    }
}
void previewVideoFrame(Canvas& c) noexcept {
    for(unsigned y=0;y<1080;y+=4) {
        const unsigned t=y*255/1080;
        const auto color=static_cast<ps5::demo::Color>(0xff000000U|((0x3A+t/3)<<16)|((0x4A+t/5)<<8)|(0x55+t/6));
        c.rectangle(0,y,1920,4,color);
    }
}
#endif
void submit(int code,Request payload) noexcept {
    pthread_mutex_lock(&viewMutex);
    if(code!=20&&command.load()==20)supersededRegion=pendingRequest.regionRequest;
    pendingRequest=payload;command.store(code);pthread_mutex_unlock(&viewMutex);
    wakeWorker();
}
bool versionParts(const char* source,unsigned (&parts)[4],unsigned& count) noexcept {
    count=0;
    if(!source)return false;
    while(*source=='v'||*source=='V')++source;
    while(*source&&count<4) {
        if(*source<'0'||*source>'9')return false;
        unsigned value=0;
        do {const unsigned digit=static_cast<unsigned>(*source-'0');if(value>(999U-digit)/10U)return false;value=value*10U+digit;++source;} while(*source>='0'&&*source<='9');
        parts[count++]=value;
        if(!*source)break;
        if(*source++!='.'||!*source)return false;
    }
    return count>0&&!*source;
}
bool newerVersion(const char* candidate,const char* current) noexcept {
    unsigned a[4]{},b[4]{},ac=0,bc=0;
    if(!versionParts(candidate,a,ac)||!versionParts(current,b,bc))return false;
    for(unsigned i=0;i<4;++i)if(a[i]!=b[i])return a[i]>b[i];
    return false;
}
void* updateChecker(void* context) noexcept {
#ifdef OPENNOW_PS4
    scePthreadSetprio(scePthreadSelf(),760);
#endif
    auto& http=*static_cast<opennow::Http*>(context);
    constexpr char endpoint[]="https://api.github.com/repos/noan511ee-dot/PBOX-NOW/releases/latest";
    const auto response=opennow::Http::request(&http,"GET",endpoint,nullptr,nullptr,nullptr);
    bool available=false;char tag[sizeof(updateVersion)]{},notes[sizeof(updateNotes)]{};
    if(!response.error&&response.status==200&&response.body) {
        cJSON* root=cJSON_ParseWithLengthOpts(response.body,response.length+1,nullptr,true);
        if(root) {
            const auto* tagField=cJSON_GetObjectItemCaseSensitive(root,"tag_name");
            const auto* bodyField=cJSON_GetObjectItemCaseSensitive(root,"body");
            const auto* draftField=cJSON_GetObjectItemCaseSensitive(root,"draft");
            const auto* prereleaseField=cJSON_GetObjectItemCaseSensitive(root,"prerelease");
            if(cJSON_IsString(tagField)&&!cJSON_IsTrue(draftField)&&!cJSON_IsTrue(prereleaseField)&&
               newerVersion(tagField->valuestring,OPENNOW_VERSION)) {
                std::snprintf(tag,sizeof(tag),"%s",tagField->valuestring);
                if(cJSON_IsString(bodyField)) {
                    const char* from=bodyField->valuestring;std::size_t out=0;
                    while(*from&&out+1<sizeof(notes)) {
                        const unsigned char ch=static_cast<unsigned char>(*from++);
                        if(ch=='\r'||ch==0x1b)continue;
                        if(ch<32&&ch!='\n'&&ch!='\t')continue;
                        notes[out++]=static_cast<char>(ch);
                    }
                    notes[out]=0;
                }
                available=true;
            }
            cJSON_Delete(root);
        }
    }
    pthread_mutex_lock(&viewMutex);
    updateAvailable=available;
    if(available) {
        std::snprintf(updateVersion,sizeof(updateVersion),"%s",tag);
        std::snprintf(updateNotes,sizeof(updateNotes),"%s",*notes?notes:"See the release page for changes.");
        std::snprintf(updateUrl,sizeof(updateUrl),"https://github.com/noan511ee-dot/PBOX-NOW/releases");
    }
    updateCheckDone.store(true);
    pthread_mutex_unlock(&viewMutex);
    updateThreadStarted.store(false);
    return nullptr;
}
bool startUpdateChecker(opennow::Http* http) noexcept {
    if(updateCheckDone||updateThreadStarted.exchange(true))return false;
#ifdef OPENNOW_PS4
    void* attributes=nullptr;
    if(scePthreadAttrInit(&attributes)!=0){updateThreadStarted.store(false);return false;}
    int result=scePthreadAttrSetstacksize(&attributes,512*1024);
    if(result==0)result=scePthreadCreate(&updateThreadHandle,&attributes,updateChecker,http,"PBOXUpdate");
    scePthreadAttrDestroy(&attributes);
    if(result!=0){updateThreadHandle=nullptr;updateThreadStarted.store(false);return false;}
#else
    pthread_attr_t attributes;
    if(pthread_attr_init(&attributes)!=0){updateThreadStarted.store(false);return false;}
    int result=pthread_attr_setstacksize(&attributes,512*1024);
    if(result==0)result=pthread_create(&updateThreadHandle,&attributes,updateChecker,http);
    pthread_attr_destroy(&attributes);
    if(result!=0){updateThreadStarted.store(false);return false;}
    updateThreadJoinable=true;
#endif
    return true;
}
void joinUpdateChecker() noexcept {
#ifdef OPENNOW_PS4
    if(updateThreadHandle){(void)scePthreadJoin(updateThreadHandle,nullptr);updateThreadHandle=nullptr;}
#else
    if(updateThreadJoinable){(void)pthread_join(updateThreadHandle,nullptr);updateThreadJoinable=false;}
#endif
}
void setUpdateNotifications(bool enabled) noexcept {
    updateNotificationsWanted.store(enabled);
    Request request;request.updateNotifications=enabled;submit(24,request);
}
int takeCommand(Request& payload) noexcept {
    pthread_mutex_lock(&viewMutex);
    const int action=command.exchange(0);
    payload=pendingRequest;pendingRequest=Request{};
    pthread_mutex_unlock(&viewMutex);
    return action;
}
void queueProfileSelection(unsigned index) noexcept {
    if(index>=profileCount)return;
    Request request;
    std::snprintf(request.profileId,sizeof(request.profileId),"%s",profileCards[index].id);
    if(profileStore&&!profileStore->rememberSelection(request.profileId)) {
        std::snprintf(profileMessage,sizeof(profileMessage),"Account selection could not be saved");
        return;
    }
    char path[384];std::snprintf(path,sizeof(path),"%s/profiles/%s/settings.bin",opennow_storage_root(),request.profileId);
    opennow::settingsFile::Saved saved;
    if(opennow::settingsFile::load(path,saved)==opennow::settingsFile::Status::loaded)
        languageArabic=saved.language==opennow::settingsFile::Language::arabic;
    else languageArabic=false;
    submit(23,request);
    profileChooser.store(false);
    profileMode=0;profilePin[0]=0;profileMessage[0]=0;
    detailOpen=false;homeReturn=false;homeRow=0;
    section=Section::recent;
    // Only the very first time this particular profile is ever selected, not every login.
    if(profileStore&&!profileStore->hasSeenWelcome(request.profileId)) {
        welcomePending=true;
        std::snprintf(welcomeProfileId,sizeof(welcomeProfileId),"%s",request.profileId);
    }
}
bool acceptSettings(const opennow::StreamSettings& settings) noexcept {
    return opennow::validateSettings(settings)==opennow::SettingsError::none&&opennow::gpu::settingsAvailable(settings);
}
#ifdef OPENNOW_PS4
// What this PS4 decodes at all. A resumed session keeps the profile it was started with, so software
// H.264 above the menus' CPU budget still plays (it may drop frames); HEVC, HDR, more than 1920x1080
// or more than 60 FPS don't.
bool playable(const opennow::StreamSettings& s) noexcept {
    return acceptSettings(s)||(opennow::validateSettings(s)==opennow::SettingsError::none&&!s.hardware());
}
// HEVC on a Pro: Videodec2 must open it before the cloud is asked for it. If it doesn't (or the last
// hardware start never came back), this launch streams hardware H.264 instead, and the stream says so.
bool hevcFallbackFor(opennow::StreamSettings& s) noexcept {
    if(s.codec()!=opennow::VideoCodec::hevc||opennow::Media::ps4HevcUsable(s))return false;
    s.mode=opennow::VideoMode::h264Hardware;s.network=opennow::NetworkPolicy::fixed;
    return true;
}
void unplayableMessage(const opennow::StreamSettings& s,char* out,std::size_t size) noexcept {
    char dimensions[32]{},rate[16]{};
    if(s.width>1920||s.height>1080)std::snprintf(dimensions,sizeof(dimensions)," \xC2\xB7 %d\xC3\x97%d",s.width,s.height);
    if(s.fps>60)std::snprintf(rate,sizeof(rate)," \xC2\xB7 %d FPS",s.fps);
    std::snprintf(out,size,"This cloud session uses %s%s%s, which this PS4 can\xE2\x80\x99t play. End it with Options + touchpad, or continue it on the device that started it.",
        s.hdr()?"HEVC HDR":s.tenBit()?"HEVC":"H.264",dimensions,rate);
}
#endif
opennow::ui::StreamCaps streamCaps() noexcept {
    using opennow::VideoMode;
    const auto mode=[](VideoMode m){return opennow::gpu::settingsAvailable(opennow::ui::modeProbe(m));};
    return {mode(VideoMode::h264Hardware),mode(VideoMode::hevcMain10SdrHardware),mode(VideoMode::hevcMain10HdrHardware)};
}
unsigned launchChoices(const opennow::StreamSettings& defaults,opennow::StreamSettings* out,unsigned capacity) noexcept {
    StreamProfile presets[static_cast<unsigned>(StreamProfile::count)];
    const unsigned count=opennow::ui::qualifiedPresets(presets,static_cast<unsigned>(StreamProfile::count),opennow::gpu::settingsAvailable);
    unsigned n=0;
    out[n++]=defaults;
    for(unsigned i=0;i<count&&n<capacity;++i)out[n++]=opennow::ui::presetFor(presets[i],defaults);
    return n;
}
void rejectLaunch(opennow::CloudView& view,const char* reason,const opennow::Game& game) noexcept {
    view.launchError=true;view.current=game;
    std::snprintf(view.message,sizeof(view.message),"Not started: %s",reason);
}
#ifdef OPENNOW_PS4
// Settings > Storage > Performance log. Remembered by a marker file beside the settings.
bool perfLogWanted=false;
void setPerfLog(bool enabled) noexcept {
    perfLogWanted=enabled;ps5::demo::setPerfLog(enabled);
    const char* marker=opennow_storage_file("ui-perf.on");
    if(enabled){if(FILE* f=std::fopen(marker,"wb"))std::fclose(f);}
    else std::remove(marker);
}
// Settings > Storage > Video statistics: live-video.status and the GPU's frame timings. On unless
// the marker video-stats.off says otherwise (live-video.status was always written before 00.16).
bool videoStatsWanted=true;
void setVideoStats(bool enabled) noexcept {
    videoStatsWanted=enabled;opennow::ps4gpu::setStatistics(enabled);
    const char* marker=opennow_storage_file("video-stats.off");
    if(!enabled){if(FILE* f=std::fopen(marker,"wb"))std::fclose(f);std::remove(opennow_storage_file("live-video.status"));}
    else std::remove(marker);
}
// Settings > Display & audio > Draw the screen with the GPU: applies when OpenNOW next starts.
bool gpuDrawWanted=true;
void setGpuDraw(bool enabled) noexcept {gpuDrawWanted=enabled;opennow::ps4gpu::setWanted(enabled);}
#endif
#ifdef OPENNOW_PS4
// Settings > Input & controllers > End session shortcut: any set of buttons held together
// ends the session while streaming. Stored as a 32-bit mask in end-shortcut.bin.
constexpr unsigned defaultEndShortcut=PS5_PAD_BUTTON_L1|PS5_PAD_BUTTON_L2|PS5_PAD_BUTTON_L3|PS5_PAD_BUTTON_R1|PS5_PAD_BUTTON_R2|PS5_PAD_BUTTON_R3;
unsigned endShortcut=defaultEndShortcut;
int shortcutRecording=0;          // 0 off, 1 waiting for every button up, 2 capturing
unsigned shortcutCapture=0;
char shortcutNote[96]{};
void saveEndShortcut(unsigned mask) noexcept {
    endShortcut=mask;
    if(FILE* f=std::fopen(opennow_storage_file("end-shortcut.bin"),"wb")){std::fwrite(&mask,sizeof(mask),1,f);std::fclose(f);}
}
void loadEndShortcut() noexcept {
    unsigned mask=0;
    if(FILE* f=std::fopen(opennow_storage_file("end-shortcut.bin"),"rb")){if(std::fread(&mask,sizeof(mask),1,f)==1&&__builtin_popcount(mask)>=2)endShortcut=mask;std::fclose(f);}
}
#endif
// Recent tab: the games last launched from this app, newest first, de-duplicated by id+store.
// recent.bin = "ONR1", record size, count, then raw Game records; written to a temp file, then renamed.
constexpr char recentMagic[4]={'O','N','R','1'};
bool recentEntry(const opennow::Game& g) noexcept {
    const auto ended=[](const char* s,std::size_t n){return std::memchr(s,0,n)!=nullptr;};
    return ended(g.id,sizeof(g.id))&&ended(g.title,sizeof(g.title))&&ended(g.store,sizeof(g.store))&&
           ended(g.art,sizeof(g.art))&&ended(g.hero,sizeof(g.hero))&&*g.id&&*g.store;
}
void saveRecent(const opennow::Game* games,unsigned count) noexcept {
    const char* path=opennow_storage_file("recent.bin");
    if(!*path)return;
    char temporary[352];std::snprintf(temporary,sizeof(temporary),"%s.tmp",path);
    FILE* f=std::fopen(temporary,"wb");
    if(!f)return;
    const std::uint32_t header[2]={static_cast<std::uint32_t>(sizeof(opennow::Game)),count};
    bool ok=std::fwrite(recentMagic,sizeof(recentMagic),1,f)==1&&std::fwrite(header,sizeof(header),1,f)==1&&
            (!count||std::fwrite(games,sizeof(opennow::Game),count,f)==count);
    ok=std::fclose(f)==0&&ok;
    if(!ok||opennow::accountFile::rename(temporary,path)!=0)opennow::accountFile::remove(temporary);
}
void loadRecent() noexcept {
    // Full CloudView is ~2 MB; the PS4 worker has a 2 MB stack.
    auto storage=std::make_unique<opennow::CloudView>();
    auto& view=*storage;
    static unsigned loadGeneration=0;
    view.state=CloudState::catalog;view.revision=1;view.generation=++loadGeneration;
    if(FILE* f=std::fopen(opennow_storage_file("recent.bin"),"rb")) {
        char magic[sizeof(recentMagic)];std::uint32_t header[2]{};
        if(std::fread(magic,sizeof(magic),1,f)==1&&!std::memcmp(magic,recentMagic,sizeof(magic))&&std::fread(header,sizeof(header),1,f)==1&&
           header[0]==sizeof(opennow::Game)&&header[1]<=opennow::ui::recentCapacity)
            for(unsigned i=0;i<header[1];++i){opennow::Game g;if(std::fread(&g,sizeof(g),1,f)!=1)break;if(recentEntry(g))view.games[view.count++]=g;}
        std::fclose(f);
    }
    pthread_mutex_lock(&viewMutex);publishedRecent=view;recentIsFallback=view.count==0;pthread_mutex_unlock(&viewMutex);
}
// Worker thread: called once a launch has produced a cloud session.
void rememberRecent(const opennow::Game& game) noexcept {
    if(!recentEntry(game))return;
    constexpr unsigned capacity=opennow::ui::recentCapacity;
    opennow::Game games[capacity];
    pthread_mutex_lock(&viewMutex);
    auto& view=publishedRecent;
    if(recentIsFallback){view.clear();view.state=CloudState::catalog;recentIsFallback=false;}
    unsigned last=view.count<capacity?view.count:capacity-1;
    bool found=false;
    for(unsigned i=0;i<view.count;++i)if(!std::strcmp(view.games[i].id,game.id)&&!std::strcmp(view.games[i].store,game.store)){last=i;found=true;break;}
    for(unsigned i=last;i>0;--i)view.games[i]=view.games[i-1];
    view.games[0]=game;
    if(!found&&view.count<capacity)++view.count;
    view.state=CloudState::catalog;++view.revision;
    const unsigned count=view.count;
    std::copy(view.games,view.games+count,games);
    pthread_mutex_unlock(&viewMutex);
    saveRecent(games,count);
}
void setArtwork(bool enabled) noexcept {
    pthread_mutex_lock(&viewMutex);const bool changed=artworkWanted!=enabled;artworkWanted=enabled;pthread_mutex_unlock(&viewMutex);
    if(changed&&artCache)artCache->setDiskEnabled(enabled);
}
void publishTile(opennow::ui::HomeTile tile) noexcept {
    pthread_mutex_lock(&viewMutex);tile.revision=publishedTile.revision+1;publishedTile=tile;pthread_mutex_unlock(&viewMutex);
}
#ifndef OPENNOW_HOST_PREVIEW
void* tileThread=nullptr;
char tileProgressStep[96]{};
bool tileAvailable() noexcept {return opennow::forwarder::available();}
void tileProgress(void*,const opennow::forwarder::Progress& progress) noexcept {
    using Phase=opennow::forwarder::Phase;
    const char* step=progress.phase==Phase::checking?"Checking for a free tile":progress.phase==Phase::downloadingIcon?"Downloading the icon":
        progress.phase==Phase::downloadingBackground?"Downloading the background":progress.phase==Phase::writing?"Writing the tile":
        progress.phase==Phase::publishing?"Preparing installation":progress.phase==Phase::installing?"Installing the tile":"Finishing";
    pthread_mutex_lock(&viewMutex);
    if(progress.phase==Phase::installing&&progress.total) {
        std::snprintf(tileProgressStep,sizeof(tileProgressStep),"Installing: %u / %u KiB",progress.completed/1024,progress.total/1024);
        step=tileProgressStep;
    }
    publishedTile.step=step;publishedTile.percent=progress.total?static_cast<unsigned>(std::uint64_t(progress.completed)*100/progress.total):0;++publishedTile.revision;
    pthread_mutex_unlock(&viewMutex);
}
void* tileWorker(void*) {
    const opennow::forwarder::Job job{&tileCancel,tileProgress,nullptr};
    const auto result=opennow::forwarder::create(tileGame,{},job);
    pthread_mutex_lock(&viewMutex);
    auto& tile=publishedTile;
    tile.stage=opennow::ui::HomeTile::Stage::done;tile.ok=result.ok();tile.error=result.error;tile.percent=100;
    tile.message=opennow::forwarder::message(result.code);
    std::memcpy(tile.titleId,result.titleId,sizeof(tile.titleId));tile.titleId[sizeof(tile.titleId)-1]=0;
    ++tile.revision;
    pthread_mutex_unlock(&viewMutex);
    tileRunning.store(false);
    return nullptr;
}
bool launchTile() noexcept {
    if(tileThread){(void)scePthreadJoin(tileThread,nullptr);tileThread=nullptr;}
    void* attributes=nullptr;
    if(scePthreadAttrInit(&attributes)!=0)return false;
    int result=scePthreadAttrSetstacksize(&attributes,1024*1024);
    if(result==0)result=scePthreadCreate(&tileThread,&attributes,tileWorker,nullptr,"opennow-tile");
    scePthreadAttrDestroy(&attributes);
    if(result!=0)tileThread=nullptr;
    return result==0;
}
#else
bool previewTileAvailable=false;
bool tileAvailable() noexcept {return previewTileAvailable;}
bool launchTile() noexcept {return true;}
#endif
void beginTile(Section s,unsigned focus) noexcept {
    opennow::ui::HomeTile next;
    pthread_mutex_lock(&viewMutex);
    const auto& view=opennow::ui::catalogFor(s,publishedCloud,publishedLibrary,publishedRecent);
    const bool found=focus<view.count;
    if(found)next.game=view.games[focus];
    pthread_mutex_unlock(&viewMutex);
    if(!found)return;
    next.stage=opennow::ui::HomeTile::Stage::working;next.step="Checking for a free tile";
    tileGame=next.game;tileCancel.store(false);tileRunning.store(true);
    publishTile(next);
    if(launchTile())return;
    tileRunning.store(false);
    next.stage=opennow::ui::HomeTile::Stage::done;next.message="Couldn\xE2\x80\x99t start the tile writer. Try again.";
    publishTile(next);
}
char accountTier[32]{};
void publish(const opennow::View& v) {
    pthread_mutex_lock(&viewMutex); published=v;
    if(published.state==State::authenticated)std::snprintf(published.tier,sizeof(published.tier),"%s",accountTier);
    pthread_mutex_unlock(&viewMutex);
}
// Append one 24-game page to a merged catalog view, skipping duplicates. Runs on the
// worker thread; the published copy is replaced under viewMutex so the UI never sees
// a half-written list.
void mergeCatalogPage(opennow::CloudView& merged,const opennow::CloudView& page) {
    merged.state=CloudState::catalog;
    // A linear scan per incoming game is O(n^2) on a 3000-game catalog; a view-based
    // hash set keeps each page merge linear while the list grows.
    std::unordered_set<std::string_view> seen;
    seen.reserve(merged.count+page.count);
    for(unsigned i=0;i<merged.count;++i)seen.insert(merged.games[i].id);
    for(unsigned i=0;i<page.count&&merged.count<opennow::catalogMaxGames;++i) {
        if(seen.insert(page.games[i].id).second)merged.games[merged.count++]=page.games[i];
    }
    merged.page=page.page;
    merged.hasNext=page.hasNext&&merged.count<opennow::catalogMaxGames;
    merged.generation=page.generation;
    merged.mergedCatalog=true;
    ++merged.revision;
    // Favorite marks are applied to the published copy, under viewMutex (mirrorCatalog, publishCatalog).
}
// The fields that change without a new page of games (queue position, message, state).
void copyCatalogStatus(opennow::CloudView& dst,const opennow::CloudView& src) noexcept {
    dst.state=src.state;dst.selected=src.selected;dst.page=src.page;
    dst.queuePosition=src.queuePosition;dst.setupStep=src.setupStep;
    dst.hasNext=src.hasNext;dst.mergedCatalog=src.mergedCatalog;dst.launchError=src.launchError;dst.sessionConflict=src.sessionConflict;
    dst.current=src.current;
    std::memcpy(dst.message,src.message,sizeof(dst.message));
}
// What a published catalog was last copied from, to tell whether its 2 MB of games need copying again.
struct CatalogMirror {
    const opennow::CloudView* source=nullptr;
    unsigned from[3]{},to[3]{};
};
// Caller holds viewMutex. True when the games were copied.
bool mirrorCatalog(opennow::CloudView& dst,const opennow::CloudView& src,CatalogMirror& mirror,bool force) {
    const unsigned from[3]{src.generation,src.revision,src.count},to[3]{dst.generation,dst.revision,dst.count};
    if(!force&&mirror.source==&src&&!std::memcmp(mirror.from,from,sizeof(from))&&!std::memcmp(mirror.to,to,sizeof(to))) {
        copyCatalogStatus(dst,src);
        return false;
    }
    dst=src;
    markFavorites(dst);
    mirror.source=&src;
    std::memcpy(mirror.from,from,sizeof(from));
    mirror.to[0]=dst.generation;mirror.to[1]=dst.revision;mirror.to[2]=dst.count;
    return true;
}
void publishCatalog(CatalogSource source) {
    pthread_mutex_lock(&viewMutex);
    if(source==CatalogSource::library){
        publishedLibrary=fullLibrary;markFavorites(publishedLibrary);
        if(recentIsFallback&&publishedLibrary.count) {
            auto& recent=publishedRecent;const unsigned revision=recent.revision+1;
            recent.clear();recent.state=CloudState::catalog;recent.revision=revision;
            recent.generation=publishedLibrary.generation;
            recent.count=std::min<unsigned>(opennow::ui::recentCapacity,publishedLibrary.count);
            std::copy(publishedLibrary.games,publishedLibrary.games+recent.count,recent.games);
            markFavorites(recent);
        }
    } else {publishedCloud=fullBrowse;markFavorites(publishedCloud);}
    rebuildFavoritesLocked();
    pthread_mutex_unlock(&viewMutex);
}
void* worker(void*) {
#ifdef OPENNOW_PS4
    // The PS4 runs equal priorities without turns. This thread receives the stream's packets and
    // sends the controller state, so it runs above the decoder (520), the converter (600) and
    // FFmpeg's threads (700).
    scePthreadSetprio(scePthreadSelf(),480);
#endif
    const auto scheduleCatalogFetch=[&](CatalogSource previous) noexcept {
        const auto canFetch=[](const opennow::CloudView& view,bool ready) noexcept {
            return ready&&view.hasNext&&view.count<opennow::catalogMaxGames&&view.page+1<opennow::catalogMaxPages;
        };
        const bool library=canFetch(fullLibrary,fullLibraryReady);
        const bool browse=canFetch(fullBrowse,fullBrowseReady);
        if(!library&&!browse){catalogFetch.active=false;return;}
        CatalogSource next=library?CatalogSource::library:CatalogSource::browse;
        if(library&&browse)next=previous==CatalogSource::library?CatalogSource::browse:CatalogSource::library;
        const auto& merged=next==CatalogSource::library?fullLibrary:fullBrowse;
        catalogFetch={true,next,merged.page+1};
    };
    const auto searchIsActive=[&]() noexcept {
        char query[sizeof(pendingSearch)]{};
        pthread_mutex_lock(&viewMutex);std::memcpy(query,pendingSearch,sizeof(query));pthread_mutex_unlock(&viewMutex);
        return query[0]!=0;
    };
    if (storageError!=0) {
        opennow::View v;v.state=State::failed;
        std::snprintf(v.message,sizeof(v.message),"Persistent storage unavailable (code %d)",storageError);
        publish(v);
        while (command.exchange(0)!=10) sceKernelUsleep(10000);
        ps5::demo::requestStop();return nullptr;
    }
    auto& http=*activeHttp;
    static opennow::Http refreshHttp;
    static opennow::Http updateHttp;
    // One process-lifetime worker owns these large bounded objects.
    static opennow::Login login(opennow::Http::request,&http,opennow::appStorage::accountPath());
    unsigned char random[16]; char id[37]{};
    if (!opennow::randomBytes(random,sizeof(random)) || !http.ready()) {
        opennow::View v; v.state=State::failed;
        std::snprintf(v.message,sizeof(v.message),"Unable to initialize secure networking"); publish(v); return nullptr;
    }
    random[6]=(random[6]&15)|64; random[8]=(random[8]&63)|128;
    std::snprintf(id,sizeof(id),"%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",random[0],random[1],random[2],random[3],random[4],random[5],random[6],random[7],random[8],random[9],random[10],random[11],random[12],random[13],random[14],random[15]);
    static opennow::Cloud cloud(opennow::Http::request,&http,opennow::Http::allowCloudEndpoint);
    static opennow::Http discoveryHttp[opennow::Cloud::maxDiscoveryWorkers];
    {
        void* contexts[opennow::Cloud::maxDiscoveryWorkers];unsigned ready=0;
        for(auto& client:discoveryHttp)if(client.ready())contexts[ready++]=&client;
        cloud.setDiscoveryContexts(contexts,ready);
    }
#ifndef OPENNOW_HOST_PREVIEW
    static opennow::Stream stream(media);
#endif
    opennow::View waitingForProfile;waitingForProfile.state=State::idle;publish(waitingForProfile);
    bool profileActive=false;
    bool catalogLoaded=false,streamAttempted=false,skipCatalogRecovery=false;
    bool signalingRecoveryAttempted=false;
    std::uint64_t streamGeneration=0;
    opennow::sessionFile::Saved retainedProfile;
    bool resumeAllowed=true,profileSaveFailed=false;
    const auto retainProfile=[&] {
        const auto& session=cloud.session();
        if(!*session.id||(cloud.view().state!=CloudState::queued&&cloud.view().state!=CloudState::ready))return true;
        if(!*login.userId())return false;
        if(!std::strcmp(retainedProfile.owner,login.userId())&&!std::strcmp(retainedProfile.sessionId,session.id)&&
           retainedProfile.settings==session.settings&&retainedProfile.audioChannels==session.audioChannels&&retainedProfile.resumeAllowed==resumeAllowed)return true;
        return opennow::sessionFile::save(OPENNOW_SESSION_PATH,login.userId(),session,resumeAllowed)==0&&
            opennow::sessionFile::load(OPENNOW_SESSION_PATH,login.userId(),retainedProfile)==opennow::sessionFile::Status::loaded;
    };
    bool forwardPending=launchArgs.status==opennow::forwarder::LaunchArgsStatus::valid;
    char streamFailure[192]{};
#ifdef OPENNOW_PS4
    bool unplayable=false;   // streamFailure is the refusal of a session this PS4 can't decode
#endif
    bool signOutCleanupFailed=false;
    opennow::ui::StreamStore store;
    store.load(OPENNOW_SETTINGS_PATH,opennow::gpu::bestSettings(),true,opennow::gpu::settingsAvailable);
    cloud.selectRegion(store.saved.region);
    int regionSaveError=0;
    unsigned regionAcknowledged=0;
    auto launchSettings=store.defaults;
    const auto recoverSession=[&](std::uint64_t now,bool savedOnly=false,const opennow::Game* requested=nullptr) {
        profileSaveFailed=false;
        opennow::Session retainedSession;
        const bool retained=opennow::sessionFile::load(OPENNOW_SESSION_PATH,login.userId(),retainedProfile)==opennow::sessionFile::Status::loaded;
        // A fresh login has no local session to resume. A global region outage
        // must not trap it in recovery; launch responses still enforce conflicts.
        if(savedOnly&&!retained)return;
        if(retained) {
            std::snprintf(retainedSession.id,sizeof(retainedSession.id),"%s",retainedProfile.sessionId);
            retainedSession.settings=retainedProfile.settings;retainedSession.audioChannels=retainedProfile.audioChannels;
        }
        const auto result=cloud.recover(login.cloudToken(),id,now,store.defaults,audioCapacity,
            retained?&retainedSession:nullptr,!retained||retainedProfile.resumeAllowed,requested);
        resumeAllowed=!retained||std::strcmp(cloud.session().id,retainedSession.id)||retainedProfile.resumeAllowed;
        if(retained&&result==opennow::RecoveryResult::none){opennow::sessionFile::remove(OPENNOW_SESSION_PATH);retainedProfile={};}
        if(*cloud.session().id) {
            launchSettings=cloud.session().settings;
            pthread_mutex_lock(&viewMutex);publishedLaunch=launchSettings;
#ifdef OPENNOW_PS4
            publishedHevcFallback=false;
#endif
            pthread_mutex_unlock(&viewMutex);
        }
    };
    char rejected[128]{};
    opennow::Game rejectedGame{};
    // Recent tab: a launch counts once it produced a cloud session (a refused launch has none).
    const auto noteLaunch=[&]{if(*cloud.session().id&&!cloud.view().launchError)rememberRecent(cloud.view().current);};
    pthread_mutex_lock(&viewMutex);publishedDefaults=store.defaults;publishedSettings=store.info;pthread_mutex_unlock(&viewMutex);
    static CatalogMirror cloudMirror,libraryMirror;
    std::string namedProfile;   // profile and account name already checked for a placeholder name
    for (;;) {
        Request request;
        const int action=takeCommand(request);
#ifdef OPENNOW_PS4
        if(profileActive) {
            bool settingsPending=false,languagePending=false;
            opennow::StreamSettings pendingSettings{};
            opennow::settingsFile::Language pendingLanguage=opennow::settingsFile::Language::english;
            pthread_mutex_lock(&viewMutex);
            settingsPending=saveRequested;pendingSettings=saveRequest;saveRequested=false;
            languagePending=languageSaveRequested;pendingLanguage=languageRequest;languageSaveRequested=false;
            pthread_mutex_unlock(&viewMutex);
            if(settingsPending&&action!=16&&action!=17)store.save(OPENNOW_SETTINGS_PATH,pendingSettings,opennow::gpu::settingsAvailable);
            if(languagePending)store.setLanguage(OPENNOW_SETTINGS_PATH,pendingLanguage);
            store.artwork(OPENNOW_SETTINGS_PATH,artworkWanted.load());
        }
#endif
        if(action==23) {
            if(*cloud.session().id||cloud.view().state==CloudState::starting||cloud.view().state==CloudState::queued||cloud.view().state==CloudState::ready) {
                profileChooser.store(true);
            } else if(profiles::Store::validId(request.profileId)) {
                opennow_set_active_profile(request.profileId);
                login.selectStoragePath(opennow_storage_file("account.bin"));
                cloud.reset();catalogLoaded=false;streamAttempted=false;streamFailure[0]=0;accountTier[0]=0;signOutCleanupFailed=false;
                catalogFetch.active=false;fullLibrary.clear();fullBrowse.clear();
                fullLibraryReady=false;fullBrowseReady=false;homeRow=0;
                std::fill(std::begin(homeColumns),std::end(homeColumns),0U);
                loadFavorites();
                store.load(OPENNOW_SETTINGS_PATH,opennow::gpu::bestSettings(),true,opennow::gpu::settingsAvailable);
                updateNotificationsWanted.store(store.saved.updateNotifications);
                if(store.saved.updateNotifications)startUpdateChecker(&updateHttp);
                cloud.selectRegion(store.saved.region);launchSettings=store.defaults;
                pthread_mutex_lock(&viewMutex);
                std::snprintf(activeProfileId,sizeof(activeProfileId),"%s",request.profileId);
                artworkWanted.store(store.saved.artworkCache);
                languageArabic.store(store.saved.language==opennow::settingsFile::Language::arabic);
                publishedDefaults=store.defaults;publishedSettings=store.info;publishedLaunch=store.defaults;
                publishedCloud=cloud.view();publishedLibrary=cloud.library();
                pthread_mutex_unlock(&viewMutex);
                loadRecent();
                opennow::View restoring;restoring.state=State::requesting;
                std::snprintf(restoring.message,sizeof(restoring.message),"Checking saved NVIDIA login...");publish(restoring);
                const std::uint64_t loginNow=sceKernelGetProcessTime()/1000000;
                // A new profile has no account.bin: go straight to NVIDIA's device-code
                // sign-in instead of waiting forever on "Contacting NVIDIA".
                if(!login.restore(id,loginNow))login.begin(id,loginNow);
                profileActive=true;
            }
        }
        if(action==10){joinUpdateChecker();ps5::demo::requestStop();return nullptr;}
        if(!profileActive){sceKernelUsleep(10000);continue;}
        if(action==10||action==11||action==18) {
            skipCatalogRecovery=action==18;
            forwardPending=false;forwardLaunchMode.store(false);
            http.cancelled.store(false);
            refreshHttp.cancelled.store(true);
#ifndef OPENNOW_HOST_PREVIEW
            stream.stop();
#endif
            streamAttempted=false;rejected[0]=0;
            login.finishAsync(sceKernelGetProcessTime()/1000000);
            const bool hadSession=*cloud.session().id;
            const bool stopped=(action==11&&!hadSession)||cloud.stop(login.cloudToken(),id);
            if(hadSession&&stopped)signOutCleanupFailed=false;
            if((stopped||action==11)&&(hadSession||action==11)){opennow::sessionFile::remove(OPENNOW_SESSION_PATH);retainedProfile={};profileSaveFailed=false;}
            if(action==10){joinUpdateChecker();ps5::demo::requestStop();return nullptr;}
            if(stopped||action==11) {
                if(action==11&&hadSession&&!stopped)signOutCleanupFailed=true;
                if(action!=18)login.cancel();
                cloud.reset();catalogLoaded=false;streamFailure[0]=0;
            }
            refreshHttp.cancelled.store(false);
        }
#ifdef OPENNOW_PS4
        if(action==22&&*cloud.session().id&&!unplayable) {
#else
        if(action==22&&*cloud.session().id) {
#endif
            forwardPending=false;forwardLaunchMode.store(false);
#ifndef OPENNOW_HOST_PREVIEW
            stream.stop();
#endif
            streamFailure[0]=0;streamAttempted=false;signalingRecoveryAttempted=true;
            recoverSession(sceKernelGetProcessTime()/1000000,false);
        }
        if (action==2) {
            forwardPending=false;forwardLaunchMode.store(false);
            http.cancelled.store(false);
#ifndef OPENNOW_HOST_PREVIEW
            stream.stop();
#endif
            streamAttempted=false;
            // End session, asked for: also the session a launch conflict found (another device's).
            if(cloud.stop(login.cloudToken(),id,true)){opennow::sessionFile::remove(OPENNOW_SESSION_PATH);retainedProfile={};profileSaveFailed=false;
#ifdef OPENNOW_PS4
                // Ended on purpose: back to the games, not to "the connection dropped".
                if(unplayable){streamFailure[0]=0;unplayable=false;}
#endif
            }
            if(!*cloud.session().id)scheduleCatalogFetch(CatalogSource::browse);
        }
        if (action==1) {
            signOutCleanupFailed=false;
            http.cancelled.store(false);
            refreshHttp.cancelled.store(true);login.stopAsync();refreshHttp.cancelled.store(false);
            if(!*cloud.session().id) {cloud.reset();catalogLoaded=false;}
            streamAttempted=false;streamFailure[0]=0;
            opennow::View v; v.state=State::requesting;
            std::snprintf(v.message,sizeof(v.message),"Contacting NVIDIA securely..."); publish(v);
            if (!login.restore(id,sceKernelGetProcessTime()/1000000))
                login.begin(id,sceKernelGetProcessTime()/1000000);
        }
        if(action==16&&request.hasSettings)store.save(OPENNOW_SETTINGS_PATH,request.settings,opennow::gpu::settingsAvailable);
        if(action==17)store.reset(OPENNOW_SETTINGS_PATH);
        const auto now=sceKernelGetProcessTime();
        login.tickAsync(now/1000000,opennow::Http::request,&refreshHttp);
        if(command.load()==18)continue;
        if(login.view().state==State::authenticated) {
            // Replace generated placeholders with NVIDIA's verified account name;
            // any name explicitly chosen by the user is preserved.
            const std::string nameCheck=std::string(activeProfileId)+'|'+login.view().displayName;
            if(profileStore&&*activeProfileId&&nameCheck!=namedProfile&&*login.view().displayName&&profiles::Store::validName(login.view().displayName)) {
                namedProfile=nameCheck;
                std::vector<profiles::Entry> entries;
                if(profileStore->list(entries))for(const auto& entry:entries)if(entry.id==activeProfileId) {
                    const bool generated=entry.name=="New User"||(entry.name.size()>7&&entry.name.compare(0,7,"Player ")==0&&
                        std::all_of(entry.name.begin()+7,entry.name.end(),[](unsigned char c){return c>='0'&&c<='9';}));
                    if(generated&&entry.name!=login.view().displayName)(void)profileStore->rename(entry.id,login.view().displayName);
                    break;
                }
            }
            if(forwardPending) {
                forwardPending=false;
                launchSettings=store.defaults;
#ifdef OPENNOW_PS4
                const bool hevcFallback=hevcFallbackFor(launchSettings);
#endif
                const unsigned audioChannels=opennow::audio::requestedChannels(launchSettings.audio_mode,audioCapacity);
                pthread_mutex_lock(&viewMutex);
                publishedCloud.state=CloudState::starting;publishedLaunch=launchSettings;
#ifdef OPENNOW_PS4
                publishedHevcFallback=hevcFallback;
#endif
                publishedAudio={audioCapacity,audioChannels,0,false};
                std::snprintf(publishedCloud.message,sizeof(publishedCloud.message),"Looking up forwarded game...");
                pthread_mutex_unlock(&viewMutex);
                cloud.launchId(launchArgs.appId,launchArgs.store,login.cloudToken(),id,now/1000000,launchSettings,audioChannels);
                noteLaunch();
                streamAttempted=false;
            }
            if(!catalogLoaded&&!forwardLaunchMode.load()) {
                publish(login.view());
                fullLibrary.clear();fullLibrary.state=CloudState::catalog;
                fullBrowse.clear();fullBrowse.state=CloudState::catalog;
                fullLibraryReady=false;fullBrowseReady=false;catalogFetch=CatalogFetch{};
                pthread_mutex_lock(&viewMutex);publishedLibrary.state=CloudState::loading;publishedCloud.state=CloudState::loading;pthread_mutex_unlock(&viewMutex);
                cloud.loadPage(CatalogSource::library,0,login.cloudToken(),id);
                if(cloud.library().state==CloudState::catalog) {
                    fullLibrary=cloud.library();fullLibraryReady=true;publishCatalog(CatalogSource::library);
                } else {
                    pthread_mutex_lock(&viewMutex);publishedLibrary=cloud.library();pthread_mutex_unlock(&viewMutex);
                }
                cloud.load(login.cloudToken(),id,"");
                if(cloud.view().state==CloudState::catalog) {
                    fullBrowse=cloud.view();fullBrowseReady=true;publishCatalog(CatalogSource::browse);
                }
                // Fetch the complete catalogs in the background, alternating sources so neither tab starves.
                scheduleCatalogFetch(CatalogSource::browse);
                catalogLoaded=true;
                if(!*accountTier&&cloud.membership(login.cloudToken(),id,login.userId(),accountTier,sizeof(accountTier)))publish(login.view());
                if(!skipCatalogRecovery)recoverSession(now/1000000,true);
                skipCatalogRecovery=false;
            }
            const auto chosen=action==5?store.launch(request.hasSettings,request.settings,opennow::gpu::settingsAvailable):std::optional<opennow::StreamSettings>{};
            if(action==5&&!*cloud.session().id&&request.index>=0&&!chosen) {
                streamFailure[0]=0;
                const auto& list=request.source==1?cloud.library():cloud.view();
                rejectedGame=request.source==2?request.game:static_cast<unsigned>(request.index)<list.count?list.games[request.index]:opennow::Game{};
                std::snprintf(rejected,sizeof(rejected),"%s",opennow::ui::settingsProblem(request.settings,opennow::gpu::settingsAvailable(request.settings)));
                pthread_mutex_lock(&viewMutex);publishedLaunch=request.settings;pthread_mutex_unlock(&viewMutex);
            }
            if(action==5&&chosen&&!*cloud.session().id&&cloud.recoveryRequired()&&request.index>=0) {
                rejected[0]=0;
                const auto& entries=request.source==1?cloud.library():cloud.view();
                if(request.source==2)recoverSession(now/1000000,false,&request.game);
                else if(static_cast<unsigned>(request.index)<entries.count)recoverSession(now/1000000,false,&entries.games[request.index]);
            }
            const bool idle=!*cloud.session().id;
            if(action==20) {
                regionAcknowledged=request.regionRequest;
                if(idle&&cloud.selectRegion(request.region)) {
                    regionSaveError=store.region(OPENNOW_SETTINGS_PATH,request.region);
                    if(regionSaveError)cloud.selectRegion(store.saved.region);
                    else cloud.refreshRegions(login.cloudToken(),id);
                } else regionSaveError=EBUSY;
            }
            if(action==21&&idle)cloud.refreshRegions(login.cloudToken(),id);
            if(action==24) {
                store.updateNotifications(OPENNOW_SETTINGS_PATH,request.updateNotifications);
                if(request.updateNotifications)startUpdateChecker(&updateHttp);
                pthread_mutex_lock(&viewMutex);publishedSettings=store.info;pthread_mutex_unlock(&viewMutex);
            }
            if(action==5&&chosen&&idle&&!cloud.recoveryRequired()&&request.index>=0) {
                catalogFetch.active=false;
                streamFailure[0]=0;rejected[0]=0;
                    signalingRecoveryAttempted=false;
                    resumeAllowed=true;profileSaveFailed=false;
                    launchSettings=*chosen;
#ifdef OPENNOW_PS4
                    const bool hevcFallback=hevcFallbackFor(launchSettings);
#endif
                    pthread_mutex_lock(&viewMutex);
                    publishedCloud.state=CloudState::starting;publishedLaunch=launchSettings;
#ifdef OPENNOW_PS4
                    publishedHevcFallback=hevcFallback;
#endif
                    std::snprintf(publishedCloud.message,sizeof(publishedCloud.message),"Starting cloud session...");
                    pthread_mutex_unlock(&viewMutex);
                    const unsigned audioChannels=opennow::audio::requestedChannels(launchSettings.audio_mode,audioCapacity);
                    pthread_mutex_lock(&viewMutex);publishedAudio={audioCapacity,audioChannels,0,false};pthread_mutex_unlock(&viewMutex);
                    if(request.source==2)cloud.launchGame(request.game,login.cloudToken(),id,now/1000000,launchSettings,audioChannels);
                    else cloud.launchEntry(request.source==1?CatalogSource::library:CatalogSource::browse,static_cast<unsigned>(request.index),
                                      login.cloudToken(),id,now/1000000,launchSettings,audioChannels);
                    noteLaunch();
                    streamAttempted=false;
            }
            if((action==6||action==7)&&idle&&!catalogFetch.active){
                streamFailure[0]=0;const unsigned pageIndex=request.index>0?static_cast<unsigned>(request.index):0;
                cloud.loadPage(CatalogSource::browse,pageIndex,login.cloudToken(),id,request.direction);
                const auto& page=cloud.view();
                if(!searchIsActive()&&page.state==CloudState::catalog){
                    if(pageIndex==0){fullBrowse.clear();fullBrowse.state=CloudState::catalog;}
                    mergeCatalogPage(fullBrowse,page);fullBrowseReady=true;publishCatalog(CatalogSource::browse);
                    scheduleCatalogFetch(CatalogSource::browse);
                }else if(!searchIsActive()&&fullBrowseReady&&page.state!=CloudState::catalog){
                    fullBrowse.state=CloudState::failed;fullBrowse.page=pageIndex;
                    std::snprintf(fullBrowse.message,sizeof(fullBrowse.message),"%s",page.message);publishCatalog(CatalogSource::browse);
                }
            }
            if(action==12&&idle&&!catalogFetch.active){
                const unsigned pageIndex=request.index>0?static_cast<unsigned>(request.index):0;
                cloud.loadPage(CatalogSource::library,pageIndex,login.cloudToken(),id,request.direction);
                const auto& page=cloud.library();
                if(page.state==CloudState::catalog){
                    if(pageIndex==0){fullLibrary.clear();fullLibrary.state=CloudState::catalog;}
                    mergeCatalogPage(fullLibrary,page);fullLibraryReady=true;publishCatalog(CatalogSource::library);
                    scheduleCatalogFetch(CatalogSource::library);
                }else if(fullLibraryReady){
                    fullLibrary.state=CloudState::failed;fullLibrary.page=pageIndex;
                    std::snprintf(fullLibrary.message,sizeof(fullLibrary.message),"%s",page.message);publishCatalog(CatalogSource::library);
                }
            }
            if(catalogFetch.active&&idle) {
                const CatalogSource completed=catalogFetch.source;
                const bool library=completed==CatalogSource::library;
                cloud.loadPage(completed,catalogFetch.page,login.cloudToken(),id);
                const auto& page=library?cloud.library():cloud.view();
                if(page.state==CloudState::catalog) {
                    auto& merged=library?fullLibrary:fullBrowse;
                    mergeCatalogPage(merged,page);
                    if(library)fullLibraryReady=true;else fullBrowseReady=true;
                    publishCatalog(completed);
                    scheduleCatalogFetch(completed);
                } else {
                    // Keep the games already merged; report the failure on the affected tab.
                    auto& merged=library?fullLibrary:fullBrowse;
                    merged.state=CloudState::failed;
                    merged.page=catalogFetch.page;
                    std::snprintf(merged.message,sizeof(merged.message),"%s",page.message);
                    if(library)fullLibraryReady=true;else fullBrowseReady=true;
                    publishCatalog(completed);
                    catalogFetch.active=false;
                }
            }
            if(action==15&&idle) {
                streamFailure[0]=0;rejected[0]=0;
                if(cloud.loginRefreshRequired()) {
                    cloud.dismissLaunchError();login.stopAsync();
                    if(!login.restore(id,now/1000000))login.begin(id,now/1000000);
                    cloud.reset();catalogLoaded=false;catalogFetch.active=false;
                    fullLibrary.clear();fullBrowse.clear();fullLibraryReady=fullBrowseReady=false;
                } else if(cloud.entitlementDenied()) {
                    const opennow::Game retry=cloud.view().current;
                    cloud.dismissLaunchError();
                    const unsigned channels=opennow::audio::requestedChannels(launchSettings.audio_mode,audioCapacity);
                    cloud.launchGame(retry,login.cloudToken(),id,now/1000000,launchSettings,channels);
                    noteLaunch();streamAttempted=false;
                } else if(cloud.recoveryRequired())recoverSession(now/1000000);
                else cloud.dismissLaunchError();
            }
            if(action==19&&idle) {
                streamFailure[0]=0;rejected[0]=0;
                cloud.dismissLaunchError();
            }
            if(action==8&&idle){
                streamFailure[0]=0;
                char search[128];
                pthread_mutex_lock(&viewMutex);std::memcpy(search,pendingSearch,sizeof(search));pthread_mutex_unlock(&viewMutex);
                catalogFetch.active=false;fullBrowseReady=false;
                cloud.load(login.cloudToken(),id,search,false);
                if(!*search&&cloud.view().state==CloudState::catalog) {
                    fullBrowse=cloud.view();fullBrowseReady=true;publishCatalog(CatalogSource::browse);
                    scheduleCatalogFetch(CatalogSource::library);
                }
            }
            if(const int pending=command.load();pending==2||pending==10||pending==11||pending==18)continue;
            const bool hadSessionBeforeTick=*cloud.session().id!=0;
            cloud.tick(login.cloudToken(),id,now/1000000);
            if(hadSessionBeforeTick&&!*cloud.session().id)scheduleCatalogFetch(CatalogSource::browse);
            if(const int pending=command.load();pending==2||pending==10||pending==11||pending==18)continue;
            if(!profileSaveFailed&&!retainProfile()) {
                profileSaveFailed=true;streamAttempted=true;
                std::snprintf(streamFailure,sizeof(streamFailure),"Could not save the session resume profile");
#ifdef OPENNOW_PS4
                unplayable=false;
#endif
            }
#ifndef OPENNOW_HOST_PREVIEW
            if(cloud.view().state==CloudState::ready&&!streamAttempted) {
                launchSettings=cloud.session().settings;
                pthread_mutex_lock(&viewMutex);publishedLaunch=launchSettings;pthread_mutex_unlock(&viewMutex);
                streamAttempted=true;
#ifdef OPENNOW_PS4
                // A session resumed from another device keeps its profile (HEVC, HDR, 4K...). Say so and
                // leave it running: Options + touchpad ends it, or the other device continues it.
                if(!playable(launchSettings)){unplayableMessage(launchSettings,streamFailure,sizeof(streamFailure));unplayable=true;}
#else
                if(!acceptSettings(launchSettings))std::snprintf(streamFailure,sizeof(streamFailure),"The accepted session profile is not qualified for this PS4");
#endif
                else {++streamGeneration;inputQueue.clear();stream.start(cloud.session(),id);}
            }
#endif
        }
#ifndef OPENNOW_HOST_PREVIEW
        if(stream.active()) {
            stream.tick(now);PS5_PadData padState{};pthread_mutex_lock(&viewMutex);padState=publishedPad;pthread_mutex_unlock(&viewMutex);
            stream.input(padState,now);stream.events(inputQueue,now);
        }
        if(stream.failed()) {
            std::snprintf(streamFailure,sizeof(streamFailure),"%s",stream.status());
#ifdef OPENNOW_PS4
            unplayable=false;
#endif
            const auto termination=stream.serverTermination();
            stream.stop();
            if(termination.present&&termination.resumable==false) {
                resumeAllowed=false;retainProfile();
                if(cloud.stop(login.cloudToken(),id)){opennow::sessionFile::remove(OPENNOW_SESSION_PATH);retainedProfile={};scheduleCatalogFetch(CatalogSource::browse);}
            } else if(!signalingRecoveryAttempted&&*cloud.session().id&&
                      std::strncmp(streamFailure,"Signaling:",10)==0) {
                // Reuse Cloud::recover's existing RESUME contract; never DELETE a
                // still-running session just because the signaling transport closed.
                signalingRecoveryAttempted=true;streamAttempted=false;
                recoverSession(now/1000000,false);
            }
        }
#endif
        pthread_mutex_lock(&viewMutex);
        // Copying and re-marking both catalogs (2 MB each) on every pass stalled this thread and held
        // viewMutex several times a second. Now only a new page of games or a command does it.
        {
            const bool browseCatalog=fullBrowseReady&&cloud.view().state==CloudState::catalog&&!*cloud.session().id;
            const bool cloudCopied=mirrorCatalog(publishedCloud,browseCatalog?fullBrowse:cloud.view(),cloudMirror,action!=0);
            const bool libraryCopied=mirrorCatalog(publishedLibrary,fullLibraryReady?fullLibrary:cloud.library(),libraryMirror,action!=0);
            if(cloudCopied||libraryCopied)rebuildFavoritesLocked();
        }
        publishedDefaults=store.defaults;publishedSettings=store.info;
        publishedNetwork=cloud.network();publishedNetwork.saveError=regionSaveError;
        publishedNetwork.selectionRequest=regionAcknowledged;
#ifndef OPENNOW_HOST_PREVIEW
        if(stream.active()){publishedAudio.negotiated=media.audioChannels.load();publishedAudio.fallback=media.audioStereoFallbacks.load()>0;}
#endif
        if(*rejected)rejectLaunch(publishedCloud,rejected,rejectedGame);
        publishedSession=*cloud.session().id!=0;
        publishedStreamFailure=*streamFailure!=0;
        if(*streamFailure) {
            if(publishedSession){publishedCloud.state=CloudState::failed;std::snprintf(publishedCloud.message,sizeof(publishedCloud.message),"%.125s | Session retained. Stop or relaunch to resume",streamFailure);}
            else std::snprintf(publishedCloud.message,sizeof(publishedCloud.message),"%s",streamFailure);
#ifdef OPENNOW_PS4
            // The refusal says what to do; relaunching would only refuse again.
            if(publishedSession&&unplayable)std::snprintf(publishedCloud.message,sizeof(publishedCloud.message),"%s",streamFailure);
#endif
        }
#ifdef OPENNOW_PS4
        publishedUnplayable=publishedSession&&*streamFailure&&unplayable;
#endif
#ifndef OPENNOW_HOST_PREVIEW
        publishedStream=stream.active();
        publishedInputReady=stream.inputReady();
        publishedStreamGeneration=streamGeneration;
        opennow::Rumble rumble;
        if(stream.takeRumble(rumble))publishedRumble={rumble,now,publishedRumble.revision+1,streamGeneration};
        if(stream.active()) {
            std::snprintf(publishedCloud.message,sizeof(publishedCloud.message),"%s",stream.status());
            const auto& timer=stream.sessionTimer();
            if(timer.active) {
                const auto elapsed=now>=timer.receivedAt?(now-timer.receivedAt)/1000000:0;
                const auto left=elapsed<timer.secondsLeft?timer.secondsLeft-elapsed:0;
                std::snprintf(publishedCloud.message,sizeof(publishedCloud.message),"Idle warning: move a control within %llu seconds",static_cast<unsigned long long>(left));
            }
        }
#endif
        pthread_mutex_unlock(&viewMutex);
        // A cancellation during a blocking request must win over its response.
        if (command.load()==2||command.load()==10||command.load()==11||command.load()==18) continue;
        auto view=login.view();
        if(signOutCleanupFailed&&view.state==State::cancelled)
            std::snprintf(view.message,sizeof(view.message),"%s The cloud session may still be running; end it from another client.",
                view.canSignOut?"Could not remove saved login. Try signing out again.":"Signed out.");
        if(forwardLaunchMode.load()) {
            if(launchArgs.status==opennow::forwarder::LaunchArgsStatus::invalid) {
                view.state=State::failed;
                std::snprintf(view.message,sizeof(view.message),"Invalid forwarder arguments. Press CIRCLE for the normal launcher");
            } else if(view.state==State::idle)std::snprintf(view.message,sizeof(view.message),"Sign in to launch this game. CIRCLE for the normal launcher");
        }
        publish(view);
        workerSleep(publishedStream?2000:100000);
    }
}

Browser& browserFor(Section s) noexcept {return browsers[s==Section::library?0:s==Section::recent?2:1];}
void syncBrowser(Section s,const opennow::CloudView& view) noexcept {
    Browser& b=browserFor(s);
    if(view.revision!=b.revision) {
        b.revision=view.revision;
        unsigned next=0;
        bool selectedFound=false;
        if((b.target==0||(detailOpen&&detailSection==s))&&*b.id)
            for(unsigned i=0;i<view.count;++i)if(!std::strcmp(view.games[i].id,b.id)){next=i;selectedFound=true;break;}
        if(b.target==2&&view.count&&!detailOpen)next=view.count-1;
        else if(b.target==1&&view.mergedCatalog&&view.count&&!detailOpen)next=std::min(b.focus+1,view.count-1);
        else if(detailOpen&&detailSection==s&&!selectedFound)detailOpen=false;
        b.focus=next;b.target=0;b.pending=-1;
    }
    if(view.count&&b.focus>=view.count)b.focus=view.count-1;
    if(view.count)std::snprintf(b.id,sizeof(b.id),"%s",view.games[b.focus].id);
}
void requestPage(Section s,unsigned page,int target,int direction=1) noexcept {
    if(s==Section::recent)return; // Kept locally; nothing to fetch.
    Browser& b=browserFor(s);
    b.target=target;b.pending=static_cast<int>(page);
    submit(s==Section::library?12:7,{static_cast<int>(page),-1,direction});
}
void launchFocused(Section s,const opennow::CloudView& view,const opennow::StreamSettings& settings) noexcept {
    const unsigned focus=browserFor(s).focus;
    // Always launch by game identity: the visible lists are merged pages, while
    // Cloud's own library()/view() only hold the last fetched page.
    Request next;next.index=static_cast<int>(focus);next.source=2;next.direction=1;next.hasSettings=true;next.settings=settings;
    if(focus<view.count)next.game=view.games[focus];
    if(s==Section::recent&&!*next.game.id)return;
    lastLaunch=next;
    hasLastLaunch=true;
    submit(5,lastLaunch);
    detailOpen=false;
    if(homeReturn){section=Section::recent;homeReturn=false;}
}
void proposeDraft(const opennow::StreamSettings& next) noexcept {
    if(opennow::ui::needsFixedNetwork(next)&&!opennow::ui::needsFixedNetwork(draft)) {
        proposal=next;proposal.network=opennow::NetworkPolicy::fixed;confirmFixed=true;
        return;
    }
    draft=next;
}
void draftCommands(unsigned pressed) noexcept {
#ifdef OPENNOW_PS4
    // No Save or Revert: a change that this PS4 can play is saved right away.
    (void)pressed;
    if(opennow::ui::changedRows(draft,publishedDefaults)&&!opennow::ui::settingsProblem(draft,acceptSettings(draft))&&!(draft==lastAutoSave)) {
        lastAutoSave=draft;
        pthread_mutex_lock(&viewMutex);saveRequest=draft;saveRequested=true;pthread_mutex_unlock(&viewMutex);
    }
#else
    if(pressed&PS5_PAD_BUTTON_SQUARE){draft=publishedDefaults;adjusted=0;}
    if((pressed&PS5_PAD_BUTTON_OPTIONS)&&opennow::ui::changedRows(draft,publishedDefaults)&&!opennow::ui::settingsProblem(draft,acceptSettings(draft))) {
        Request request;request.hasSettings=true;request.settings=draft;submit(16,request);
    }
#endif
}
void editStream(unsigned pressed,const opennow::ui::StreamCaps& caps) noexcept {
    using opennow::ui::StreamRow;
    const auto row=static_cast<StreamRow>(settingsRow);
    const int direction=(pressed&PS5_PAD_BUTTON_RIGHT)?1:(pressed&PS5_PAD_BUTTON_LEFT)?-1:0;
    const int common=(pressed&PS5_PAD_BUTTON_R1)?1:(pressed&PS5_PAD_BUTTON_L1)?-1:0;
    const auto before=draft;
    if(direction&&row==StreamRow::preset) {
        StreamProfile presets[static_cast<unsigned>(StreamProfile::count)];
        const unsigned count=opennow::ui::qualifiedPresets(presets,static_cast<unsigned>(StreamProfile::count),opennow::gpu::settingsAvailable);
        int at=-1;
        for(unsigned i=0;i<count;++i)if(opennow::ui::presetFor(presets[i],draft)==draft)at=static_cast<int>(i);
        const int next=at<0?(direction>0?0:static_cast<int>(count)-1):std::clamp(at+direction,0,static_cast<int>(count)-1);
        if(count)proposeDraft(opennow::ui::presetFor(presets[next],draft));
    }
    if(direction&&row==StreamRow::decoding)proposeDraft(opennow::ui::withHardware(draft,direction<0,caps));
    if(direction&&row==StreamRow::codec)proposeDraft(opennow::ui::withHevc(draft,direction>0,caps));
    if(direction&&row==StreamRow::hdr)draft=opennow::ui::withHdr(draft,direction>0,caps);
    if(direction&&(row==StreamRow::fps||row==StreamRow::bitrate))draft=opennow::ui::stepValue(draft,row,direction);
    if((direction&&row==StreamRow::resolution)||(common&&(row==StreamRow::resolution||row==StreamRow::fps||row==StreamRow::bitrate)))
        draft=opennow::ui::stepCommon(draft,row,direction?direction:common);
    if(pressed&PS5_PAD_BUTTON_CROSS) {
        if(row==StreamRow::reset) {
#ifdef OPENNOW_PS4
            pthread_mutex_lock(&viewMutex);saveRequested=false;pthread_mutex_unlock(&viewMutex);
#endif
            submit(17,{});
        }
        else numberEdit=opennow::ui::beginEdit(row,draft);
    }
    draftCommands(pressed);
    if(draft==before)return;
    adjusted=row==StreamRow::decoding&&!draft.hardware()?opennow::ui::rowCount(opennow::ui::changedRows(before,draft)&~opennow::ui::rowBit(StreamRow::decoding)):0;
}
void editField(unsigned pressed) noexcept {
    auto& e=numberEdit;
    if((pressed&PS5_PAD_BUTTON_LEFT)&&e.cursor>0)--e.cursor;
    if((pressed&PS5_PAD_BUTTON_RIGHT)&&e.cursor+1<e.length)++e.cursor;
    if(pressed&PS5_PAD_BUTTON_UP)opennow::ui::changeDigit(e,1);
    if(pressed&PS5_PAD_BUTTON_DOWN)opennow::ui::changeDigit(e,-1);
    if(pressed&(PS5_PAD_BUTTON_L1|PS5_PAD_BUTTON_R1))
        opennow::ui::setEdit(e,opennow::ui::stepCommon(opennow::ui::applyEdit(e,draft),e.row,(pressed&PS5_PAD_BUTTON_R1)?1:-1));
    if(pressed&PS5_PAD_BUTTON_CROSS) {
        const auto candidate=opennow::ui::applyEdit(e,draft);
#ifdef OPENNOW_PS4
        // Only values this PS4 plays: a draft that can't be saved isn't worth typing in.
        if(acceptSettings(candidate)){if(!(candidate==draft))adjusted=0;draft=candidate;e={};}
#else
        if(opennow::validateSettings(candidate)==opennow::SettingsError::none){if(!(candidate==draft))adjusted=0;draft=candidate;e={};}
#endif
    }
    if(pressed&PS5_PAD_BUTTON_CIRCLE)e={};
}

void syncCatalog(opennow::CloudView& dst,const opennow::CloudView& src) {
    // Copy the 2 MB game array only when a page was published. Every other frame
    // only the small status fields can change (queue position, message, state).
    if(dst.generation!=src.generation||dst.revision!=src.revision||dst.count!=src.count) {
        dst=src;
        return;
    }
    copyCatalogStatus(dst,src);
}
struct CloudUiStamp {
    opennow::CloudState state=opennow::CloudState::idle;
    unsigned generation=0,revision=0,count=0,selected=0,page=0;
    int queuePosition=-1,setupStep=-1;
    bool hasNext=false,mergedCatalog=false,launchError=false,sessionConflict=false;
    opennow::Game current{};
    char message[192]{};
    bool matches(const opennow::CloudView& view) const noexcept {
        return state==view.state&&generation==view.generation&&revision==view.revision&&count==view.count&&selected==view.selected&&page==view.page&&
            queuePosition==view.queuePosition&&setupStep==view.setupStep&&hasNext==view.hasNext&&mergedCatalog==view.mergedCatalog&&
            launchError==view.launchError&&sessionConflict==view.sessionConflict&&std::memcmp(&current,&view.current,sizeof(current))==0&&
            std::strcmp(message,view.message)==0;
    }
    void capture(const opennow::CloudView& view) noexcept {
        state=view.state;generation=view.generation;revision=view.revision;count=view.count;selected=view.selected;page=view.page;
        queuePosition=view.queuePosition;setupStep=view.setupStep;hasNext=view.hasNext;mergedCatalog=view.mergedCatalog;
        launchError=view.launchError;sessionConflict=view.sessionConflict;current=view.current;
        std::memcpy(message,view.message,sizeof(message));
    }
};
// "HH:MM" in the console's time zone.
const char* clockLabel() noexcept {
    static char text[8]{};
    std::time_t seconds=std::time(nullptr);
    std::tm parts{};
#ifdef OPENNOW_PS4
    // The homebrew C runtime has no time zone of its own: ask the system (4 zone minutes, 5 summer time).
    static int offsetMinutes=0;
    static bool asked=false;
    if(!asked) {
        int zone=0,summer=0;
        if(sceSystemServiceParamGetInt(4,&zone)==0)offsetMinutes=zone;
        if(sceSystemServiceParamGetInt(5,&summer)==0&&summer)offsetMinutes+=60;
        asked=true;
    }
    seconds+=static_cast<std::time_t>(offsetMinutes)*60;
    const bool ok=gmtime_r(&seconds,&parts)!=nullptr;
#else
    const bool ok=localtime_r(&seconds,&parts)!=nullptr;
#endif
    if(ok)std::snprintf(text,sizeof(text),"%02d:%02d",parts.tm_hour%24,parts.tm_min%60);
    return text;
}
bool draw(ps5::demo::Canvas& c) noexcept {
    if (pad<0) {
        int user=-1;
        if (sceUserServiceGetInitialUser(&user)==0) pad=scePadOpen(user,0,0,nullptr);
#ifdef OPENNOW_PS4
        if(user>=0)opennow::ps4hid::open(user);
#endif
    }
    PS5_PadData data{};
    unsigned pressed=0;
    bool endCombo=false;
    bool physicalCirclePressed=false;
#ifdef OPENNOW_PS4
    unsigned heldUnion=0;bool shortcutEdge=false;
    const unsigned shortcut=endShortcut;
    // Options-combo edges (keyboard, launcher, back-hold): both buttons must appear together
    // within the SAME buffered sample, not "Triangle's edge somewhere in the batch, Options
    // still held in only the batch's last sample" - that version missed a normal quick tap
    // whenever Options was released a sample or two before the batch's final entry.
    bool keyboardComboEdge=false,launcherComboEdge=false,backComboEdge=false;
    constexpr unsigned keyboardButtons=PS5_PAD_BUTTON_OPTIONS|PS5_PAD_BUTTON_TRIANGLE;
    constexpr unsigned launcherButtons=PS5_PAD_BUTTON_OPTIONS|PS5_PAD_BUTTON_R3;
    constexpr unsigned backComboButtons=PS5_PAD_BUTTON_OPTIONS|PS5_PAD_BUTTON_SQUARE;
#endif
#ifdef OPENNOW_PS4
    // scePadRead returns every state since the last call (up to 64), so a press shorter than a
    // frame (a quick touchpad click for End session) still counts.
    static PS5_PadData states[64];
    const int read=pad>=0?scePadRead(pad,states,64):-1;
    constexpr unsigned endButtons=PS5_PAD_BUTTON_OPTIONS|PS5_PAD_BUTTON_TOUCH_PAD;
    if (read>0) {
        for (int i=0;i<read;++i) {
            if (!states[i].connected) {lastButtons=0;continue;}
            endCombo|=(states[i].buttons&endButtons)==endButtons&&(lastButtons&endButtons)!=endButtons;
            heldUnion|=states[i].buttons;
            shortcutEdge|=shortcut&&(states[i].buttons&shortcut)==shortcut&&(lastButtons&shortcut)!=shortcut;
            keyboardComboEdge|=(states[i].buttons&keyboardButtons)==keyboardButtons&&(lastButtons&keyboardButtons)!=keyboardButtons;
            launcherComboEdge|=(states[i].buttons&launcherButtons)==launcherButtons&&(lastButtons&launcherButtons)!=launcherButtons;
            backComboEdge|=(states[i].buttons&backComboButtons)==backComboButtons&&(lastButtons&backComboButtons)!=backComboButtons;
            pressed|=states[i].buttons & ~lastButtons; lastButtons=states[i].buttons;
        }
        data=states[read-1];
        if (!data.connected) {lastButtons=0;pressed=0;data=PS5_PadData{};}
    } else if (pad>=0 && read==0 && scePadReadState(pad,&data)==0 && data.connected) {
        endCombo=(data.buttons&endButtons)==endButtons&&(lastButtons&endButtons)!=endButtons;
        heldUnion=data.buttons;
        shortcutEdge=shortcut&&(data.buttons&shortcut)==shortcut&&(lastButtons&shortcut)!=shortcut;
        keyboardComboEdge=(data.buttons&keyboardButtons)==keyboardButtons&&(lastButtons&keyboardButtons)!=keyboardButtons;
        launcherComboEdge=(data.buttons&launcherButtons)==launcherButtons&&(lastButtons&launcherButtons)!=launcherButtons;
        backComboEdge=(data.buttons&backComboButtons)==backComboButtons&&(lastButtons&backComboButtons)!=backComboButtons;
        pressed=data.buttons & ~lastButtons; lastButtons=data.buttons;
    } else {lastButtons=0;data=PS5_PadData{};}
    if(shortcutRecording) {
        if(shortcutRecording==1&&!data.buttons&&!heldUnion){shortcutRecording=2;shortcutCapture=0;}
        else if(shortcutRecording==2) {
            shortcutCapture|=heldUnion;
            if(!data.buttons&&shortcutCapture) {
                shortcutRecording=0;
                if(__builtin_popcount(shortcutCapture)>=2){saveEndShortcut(shortcutCapture);std::snprintf(shortcutNote,sizeof(shortcutNote),"Saved.");}
                else std::snprintf(shortcutNote,sizeof(shortcutNote),"Use at least two buttons. The shortcut was not changed.");
            }
        }
        pressed=0;endCombo=false;shortcutEdge=false;keyboardComboEdge=launcherComboEdge=backComboEdge=false;
    }
    physicalCirclePressed=(pressed&PS5_PAD_BUTTON_CIRCLE)!=0;
    // Circle-confirm consoles: Cross and Circle trade places in the menus only. `pressed` drives the
    // menus; the game gets data.buttons, the end shortcut and its recording the raw states above.
    if(circleConfirms) {
        constexpr unsigned pair=PS5_PAD_BUTTON_CROSS|PS5_PAD_BUTTON_CIRCLE;
        if((pressed&pair)==PS5_PAD_BUTTON_CROSS||(pressed&pair)==PS5_PAD_BUTTON_CIRCLE)pressed^=pair;
    }
#else
    bool keyboardComboEdge=false,launcherComboEdge=false,backComboEdge=false;
    if (pad>=0 && scePadReadState(pad,&data)==0 && data.connected) {
        endCombo=(data.buttons&PS5_PAD_BUTTON_OPTIONS)&&(data.buttons&~lastButtons&PS5_PAD_BUTTON_TOUCH_PAD);
        keyboardComboEdge=(data.buttons&PS5_PAD_BUTTON_OPTIONS)&&(data.buttons&~lastButtons&PS5_PAD_BUTTON_TRIANGLE);
        launcherComboEdge=(data.buttons&PS5_PAD_BUTTON_OPTIONS)&&(data.buttons&~lastButtons&PS5_PAD_BUTTON_R3);
        backComboEdge=(data.buttons&PS5_PAD_BUTTON_OPTIONS)&&(data.buttons&~lastButtons&PS5_PAD_BUTTON_SQUARE);
        pressed=data.buttons & ~lastButtons; lastButtons=data.buttons;
    } else {lastButtons=0;data=PS5_PadData{};}
    physicalCirclePressed=(pressed&PS5_PAD_BUTTON_CIRCLE)!=0;
#endif
    // The app was launched with Cross (or the pad still reports it): wait for a real
    // release before the profile screen accepts input, otherwise it would immediately
    // select the first account and jump to NVIDIA sign-in.
    if(profileChooser.load()&&profilesInputGate) {
        if(data.buttons==0)profilesInputGate=false;
        else pressed=0;
    }
    static opennow::View v;
    static opennow::CloudView cv,lv,rv,fv;
    bool streaming=false,inputReady=false,sessionOwned=false,streamFailed=false;
    opennow::RumbleNotice rumbleNotice;
    std::uint64_t rumbleSession=0;
    opennow::StreamSettings defaults,launch;opennow::ui::SettingsInfo settings;opennow::ui::AudioInfo audio;
    static opennow::NetworkView network;
    bool updateReady=false;char shownUpdateVersion[sizeof(updateVersion)]{},shownUpdateNotes[sizeof(updateNotes)]{},shownUpdateUrl[sizeof(updateUrl)]{};
    unsigned cancelledRegion=0;
    static opennow::ui::HomeTile tile;
    static char tileStep[96];
    pthread_mutex_lock(&viewMutex);
    tile=publishedTile;
    std::snprintf(tileStep,sizeof(tileStep),"%s",tile.step);
    tile.step=tileStep;
    v=published;
    syncCatalog(cv,publishedCloud);syncCatalog(lv,publishedLibrary);
    syncCatalog(rv,publishedRecent);syncCatalog(fv,publishedFavorites);
    streaming=publishedStream;inputReady=publishedInputReady;sessionOwned=publishedSession;
#ifdef OPENNOW_PS4
    if(streaming)opennow_menu_audio_pause();else opennow_menu_audio_resume();
#endif
    streamFailed=publishedStreamFailure;defaults=publishedDefaults;launch=publishedLaunch;settings=publishedSettings;audio=publishedAudio;
    network=publishedNetwork;
    updateReady=updateAvailable;
    std::snprintf(shownUpdateVersion,sizeof(shownUpdateVersion),"%s",updateVersion);
    std::snprintf(shownUpdateNotes,sizeof(shownUpdateNotes),"%s",updateNotes);
    std::snprintf(shownUpdateUrl,sizeof(shownUpdateUrl),"%s",updateUrl);
    cancelledRegion=supersededRegion;
    rumbleNotice=publishedRumble;rumbleSession=publishedStreamGeneration;
#ifdef OPENNOW_PS4
    const bool unplayable=publishedUnplayable;
    const bool hevcFallback=publishedHevcFallback;
#endif
    pthread_mutex_unlock(&viewMutex);
#ifdef OPENNOW_PS4
    // USB keyboard and mouse, and the PS4 keyboard dialog (which owns the controller while open).
    opennow::ps4hid::KeyEvent keyEvents[48];
    const unsigned keyCount=opennow::ps4hid::keys(keyEvents,48);
    const auto mouseFrame=opennow::ps4hid::mouse();
    {
        char imeText[160];
        const auto ime=opennow::ps4hid::imePoll(imeText,sizeof(imeText));
        if(ime==opennow::ps4hid::Ime::done&&imeTarget==ImeTarget::search&&searchInput.open) {
            std::snprintf(searchInput.text,sizeof(searchInput.text),"%s",imeText);
            if(*searchInput.text)pressed|=PS5_PAD_BUTTON_OPTIONS;   // the dialog's Search key runs it
        }
        if(ime==opennow::ps4hid::Ime::done&&imeTarget==ImeTarget::game)pendingTyping+=imeText;
        if(ime==opennow::ps4hid::Ime::done&&imeTarget==ImeTarget::profileName&&profileStore&&profileSelected<profileCount) {
            if(profileStore->rename(profileCards[profileSelected].id,imeText)){refreshProfileCards();std::snprintf(profileMessage,sizeof(profileMessage),"Profile renamed");}
            else std::snprintf(profileMessage,sizeof(profileMessage),"Could not rename profile");
        }
        if(ime==opennow::ps4hid::Ime::done||ime==opennow::ps4hid::Ime::cancelled)imeTarget=ImeTarget::none;
    }
    const bool imeBusy=opennow::ps4hid::imeActive();
    if(imeBusy){pressed=0;endCombo=false;}
    if(!streaming&&!imeBusy)for(unsigned i=0;i<keyCount;++i) {
        const auto& k=keyEvents[i];
        if(!k.down)continue;
        if(searchInput.open) {
            // Type straight into the search field.
            const auto length=std::strlen(searchInput.text);
            if(k.hid==0x2a)searchInput.erase();
            else if(k.hid==0x28||k.hid==0x58)pressed|=PS5_PAD_BUTTON_OPTIONS;
            else if(k.hid==0x29)pressed|=PS5_PAD_BUTTON_CIRCLE;
            else if(k.ch&&length+1<sizeof(searchInput.text)){searchInput.text[length]=(k.ch>='a'&&k.ch<='z')?static_cast<char>(k.ch-32):k.ch;searchInput.text[length+1]=0;}
            continue;
        }
        // Menus: arrows move, Enter confirms, Esc/Backspace go back, Tab and Shift+Tab switch tabs.
        switch(k.hid) {
        case 0x52: pressed|=PS5_PAD_BUTTON_UP;break;
        case 0x51: pressed|=PS5_PAD_BUTTON_DOWN;break;
        case 0x50: pressed|=PS5_PAD_BUTTON_LEFT;break;
        case 0x4f: pressed|=PS5_PAD_BUTTON_RIGHT;break;
        case 0x28: case 0x58: case 0x2c: pressed|=PS5_PAD_BUTTON_CROSS;break;
        case 0x29: case 0x2a: pressed|=PS5_PAD_BUTTON_CIRCLE;break;
        case 0x2b: pressed|=(opennow::ps4hid::modifiers()&opennow::modifierShift)?PS5_PAD_BUTTON_L1:PS5_PAD_BUTTON_R1;break;
        default: break;
        }
    }
#endif
    if(v.state!=State::authenticated||streaming||sessionOwned)regionPending=false;
    if(regionPending&&(network.selectionRequest==regionSequence||cancelledRegion==regionSequence))regionPending=false;
    if(regionPending) {
        std::snprintf(network.preferred,sizeof(network.preferred),"%s",pendingRegion);
        network.saving=true;network.saveError=0;network.error[0]=0;
    }
    if(settings.revision!=draftRevision){draft=defaults;draftRevision=settings.revision;adjusted=0;numberEdit={};confirmFixed=false;}
    const auto now=sceKernelGetProcessTime();
    static opennow::MenuInputRepeat menuRepeat;
#ifdef OPENNOW_PS4
    if(streaming||imeBusy)menuRepeat.reset();
    else pressed=menuRepeat.update(pressed,data.buttons,now);
#else
    if(streaming)menuRepeat.reset();
    else pressed=menuRepeat.update(pressed,data.buttons,now);
#endif
    constexpr unsigned launchChoiceCapacity=1+static_cast<unsigned>(StreamProfile::count);
    static opennow::StreamSettings cachedDefaults{};
    static opennow::StreamSettings cachedChoices[launchChoiceCapacity]{};
    static opennow::ui::StreamCaps cachedCaps{};
    static unsigned cachedChoiceCount=0;
    static bool choicesReady=false;
    if(!choicesReady||!(cachedDefaults==defaults)) {
        cachedCaps=streamCaps();
        cachedChoiceCount=launchChoices(defaults,cachedChoices,launchChoiceCapacity);
        cachedDefaults=defaults;
        choicesReady=true;
    }
    const auto& caps=cachedCaps;
    const auto* choices=cachedChoices;
    const unsigned choiceCount=cachedChoiceCount;
    if(detailChoice>=choiceCount)detailChoice=0;
    detailAction=!streaming&&tileAvailable()?"Add to Home Screen":nullptr;
#ifdef OPENNOW_PS4
    if(!streaming&&!keyboard.open&&!launcher.active&&
       (pressed&(PS5_PAD_BUTTON_UP|PS5_PAD_BUTTON_DOWN|PS5_PAD_BUTTON_LEFT|PS5_PAD_BUTTON_RIGHT|PS5_PAD_BUTTON_CROSS|PS5_PAD_BUTTON_CIRCLE)))
        opennow_menu_audio_navigation();
#endif
    const bool input=pressed!=0;
    if(artCache)artCache->setPaused(streaming||sessionOwned||cv.state==CloudState::starting||cv.state==CloudState::queued||cv.state==CloudState::ready);
    syncBrowser(Section::library,lv);
    syncBrowser(Section::browse,cv);
    syncBrowser(Section::recent,rv);
    if(v.state!=State::authenticated||streaming||sessionOwned){searchInput.open=false;detailOpen=false;confirmSignOut=false;}
    const bool typing=keyboard.open, pointing=launcher.active;
    const bool padLost=padConnected&&!data.connected;
    padConnected=data.connected;
    if(padLost||!streaming){keyboard.hide();launcher.active=false;}
    suppressed&=data.buttons;
    if(streaming&&keyboardComboEdge) {
        if(keyboard.open)keyboard.hide();
        else keyboard.show();
        pressed&=~PS5_PAD_BUTTON_TRIANGLE;
    } else if(streaming&&launcherComboEdge) {
        launcher.active=!launcher.active;keyboard.hide();
        suppressed|=PS5_PAD_BUTTON_OPTIONS|PS5_PAD_BUTTON_R3;pressed&=~PS5_PAD_BUTTON_R3;
    } else if(keyboard.open) {
        if(pressed&PS5_PAD_BUTTON_LEFT)keyboard.move(-1,0);
        if(pressed&PS5_PAD_BUTTON_RIGHT)keyboard.move(1,0);
        if(pressed&PS5_PAD_BUTTON_UP)keyboard.move(0,-1);
        if(pressed&PS5_PAD_BUTTON_DOWN)keyboard.move(0,1);
        if(inputReady&&(pressed&PS5_PAD_BUTTON_CROSS))keyboard.press(keyboard.selected,inputQueue);
        if(inputReady&&(pressed&PS5_PAD_BUTTON_SQUARE))keyboard.press(opennow::StreamKeyboard::backspaceKey,inputQueue);
        if(inputReady&&(pressed&PS5_PAD_BUTTON_TRIANGLE))keyboard.press(opennow::StreamKeyboard::spaceKey,inputQueue);
        if(pressed&PS5_PAD_BUTTON_L1)keyboard.shift=!keyboard.shift;
#ifdef OPENNOW_PS4
        if(inputReady&&(pressed&PS5_PAD_BUTTON_R1)&&opennow::ps4hid::imeOpen(u"Type in the game",nullptr,false))imeTarget=ImeTarget::game;
#endif
        if(pressed&PS5_PAD_BUTTON_CIRCLE)keyboard.hide();
        pressed&=PS5_PAD_BUTTON_TOUCH_PAD;
    } else if(streaming&&backComboEdge) {
        backHeld=true;suppressed|=PS5_PAD_BUTTON_OPTIONS|PS5_PAD_BUTTON_SQUARE;pressed&=~PS5_PAD_BUTTON_SQUARE;
    } else if(launcher.active) {
        if(pressed&PS5_PAD_BUTTON_TRIANGLE)keyboard.show();
        if(pressed&PS5_PAD_BUTTON_SQUARE)launcher.cycleSpeed();
        pressed&=PS5_PAD_BUTTON_TOUCH_PAD;
    }
    if((typing&&!keyboard.open)||(pointing&&!launcher.active))suppressed|=data.buttons;
    if(padLost||typing!=keyboard.open||pointing!=launcher.active){inputQueue.cancel();sentMouse=0;launcher.reset();}
    backHeld=backHeld&&streaming&&!keyboard.open&&(data.buttons&PS5_PAD_BUTTON_SQUARE);
    PS5_PadData gamePad=data;
    gamePad.buttons=(data.buttons&~(PS5_PAD_BUTTON_TOUCH_PAD|suppressed))|(backHeld?PS5_PAD_BUTTON_TOUCH_PAD:0);
#ifdef OPENNOW_PS4
    if(keyboard.open||imeBusy) {
#else
    if(keyboard.open) {
#endif
        gamePad=PS5_PadData{};gamePad.connected=data.connected;
        gamePad.leftStick={128,128};gamePad.rightStick={128,128};
    }
    else if(launcher.active) {
        gamePad=PS5_PadData{};gamePad.connected=data.connected;
        gamePad.leftStick={128,128};gamePad.rightStick={128,128};
        gamePad.buttons=backHeld?PS5_PAD_BUTTON_TOUCH_PAD:0;
    }
    static opennow::RumbleOutput rumbleOutput;
    static PS5_PadVibration previousMotors{};
    const auto motors=rumbleOutput.update(rumbleNotice,rumbleSession,
        streaming&&inputReady&&data.connected&&!keyboard.open&&!launcher.active&&command.load()==0,
        launch.vibration_intensity,now);
    if(pad>=0&&(motors.large_motor!=previousMotors.large_motor||motors.small_motor!=previousMotors.small_motor)) {
        if(scePadSetVibration(pad,&motors)>=0)previousMotors=motors;
    }
    const bool pointerInput=streaming&&inputReady&&!keyboard.open;
#ifdef OPENNOW_PS4
    if(streaming&&inputReady&&!imeBusy) {
        const auto mods=opennow::ps4hid::modifiers();
        for(unsigned i=0;i<keyCount;++i)inputQueue.rawKey({keyEvents[i].vk,keyEvents[i].scan,mods},keyEvents[i].down);
        if(mouseFrame.dx||mouseFrame.dy)inputQueue.move(mouseFrame.dx,mouseFrame.dy);
        if(mouseFrame.wheel)inputQueue.wheel(0,mouseFrame.wheel*120);
        for(std::uint8_t b=1;b<=5;++b) {
            if(mouseFrame.pressed&(1U<<b))inputQueue.button(b,true);
            if(mouseFrame.released&(1U<<b))inputQueue.button(b,false);
        }
        while(!pendingTyping.empty()) {
            opennow::KeyStroke stroke;
            if(!typedStroke(pendingTyping.front(),stroke)){pendingTyping.erase(0,1);continue;}
            if(!inputQueue.key(stroke))break;
            pendingTyping.erase(0,1);
        }
    } else if(!streaming)pendingTyping.clear();
#endif
    const auto motion=touchMouse.update(data,pointerInput);
    const auto pointer=launcher.update(data,now,pointerInput);
    inputQueue.move(motion.dx+pointer.dx,motion.dy+pointer.dy);
    if((pointer.wheelX||pointer.wheelY)&&inputQueue.wheel(pointer.wheelX,pointer.wheelY))launcher.wheelSent(now);
    const unsigned wanted=((touchMouse.held==opennow::TouchMouse::left||pointer.left)?1U<<1:0U)|
                          ((touchMouse.held==opennow::TouchMouse::right||pointer.right)?1U<<3:0U);
    for(const std::uint8_t b:{std::uint8_t(1),std::uint8_t(3)}) {
        const unsigned bit=1U<<b;
        if(((wanted^sentMouse)&bit)&&inputQueue.button(b,(wanted&bit)!=0))sentMouse^=bit;
    }
    pthread_mutex_lock(&viewMutex);publishedPad=gamePad;pthread_mutex_unlock(&viewMutex);
    if(streaming)wakeWorker();   // send this pad sample now, not on the worker's next tick
    const auto screenNow=[&]{return opennow::ui::screenFor({v,cv,lv,section,streaming,sessionOwned,streamFailed,searchInput.open,detailOpen,&rv});};
    // Start screen: waits for a press, then plays a short exit before the user picker.
    bool introShowing=startupIntro.load();
    if(introShowing) {
        if(!startupIntroLeaveUs) {
            if(pressed&(PS5_PAD_BUTTON_CROSS|PS5_PAD_BUTTON_CIRCLE|PS5_PAD_BUTTON_OPTIONS|PS5_PAD_BUTTON_TOUCH_PAD))startupIntroLeaveUs=now?now:1;
        } else if(now-startupIntroLeaveUs>=startupLeaveUs) {
            startupIntro.store(false);startupIntroLeaveUs=0;startupIntroReleasePending=true;introShowing=false;
        }
    } else startupIntroLeaveUs=0;
    Screen screen=screenNow();
    if(introShowing)screen=Screen::intro;
    else if(profileChooser.load())screen=Screen::profiles;
    else if(welcomePending&&!streaming)screen=Screen::welcome;
    static char dismissedUpdateVersion[sizeof(updateVersion)]{};
    if(std::strcmp(dismissedUpdateVersion,shownUpdateVersion)!=0)updateNoticeDismissed=false;
    if(!introShowing&&!profileChooser.load()&&!welcomePending&&!streaming&&v.state==State::authenticated&&updateReady&&
       updateNotificationsWanted.load()&&!updateNoticeDismissed)screen=Screen::updateNotice;
    if(introShowing) {
        // The press belongs to the start screen only.
        pressed=0;
    } else if(startupIntroReleasePending) {
        // Require a release after the opener so a held launch button cannot activate a profile.
        if(data.buttons==0)startupIntroReleasePending=false;
        else pressed=0;
    }
    if(!streaming&&screen==Screen::launching&&
       ((pressed&PS5_PAD_BUTTON_CIRCLE)||physicalCirclePressed)) {
        // Circle leaves the queue/launch page; unlike the general close-app action, this
        // cancels the pending cloud session and returns to the currently selected games tab.
        if(activeHttp)activeHttp->cancelled.store(true);
        submit(2,{});pressed=0;
    } else if(forwardLaunchMode.load()&&!streaming&&(pressed&PS5_PAD_BUTTON_CIRCLE)) {
        if(activeHttp)activeHttp->cancelled.store(true);
        submit(screen==Screen::signIn&&v.canSignOut?11:18,{});pressed=0;
    }
    if(screen!=Screen::detail)detailOpen=false;
    if(screen!=Screen::settings){confirmSignOut=confirmClear=confirmFixed=false;numberEdit={};}
    const bool topLevel=screen==Screen::grid||screen==Screen::catalogEmpty||screen==Screen::catalogError||
                        screen==Screen::catalogLoading||screen==Screen::settings||screen==Screen::profiles;
    if(screen==Screen::profiles&&!searchInput.open) {
        const auto back=[&] {
            if(profileMode==1||profileMode==3) {
                const auto n=std::strlen(profilePin);
                if(n){profilePin[n-1]=0;return;}
                profilePin[0]=0;profileReturnMode=0;
                profileMode=profileMode==1?0:2;
            } else if(profileMode==4)profileMode=2;
            else if(profileMode==2){profileMode=0;profileOption=0;}
            else if(section==Section::accounts){profileChooser.store(false);section=Section::recent;homeRow=0;}
        };
        if(profileMode!=0)profilePowerFocus=false;
        if(profileMode!=1&&profileMode!=3)profilePinDueUs=0;
        if(profilePowerFocus) {
            if(pressed&(PS5_PAD_BUTTON_UP|PS5_PAD_BUTTON_CIRCLE))profilePowerFocus=false;
            else if(pressed&PS5_PAD_BUTTON_CROSS) {
#ifdef OPENNOW_PS4
                if(!workerStarted)ps5::demo::requestStop();else submit(10,{});
#else
                submit(10,{});
#endif
            }
            pressed=0;
        }
        if(pressed&PS5_PAD_BUTTON_CIRCLE)back();
        if(profileMode==0) {
            if(pressed&PS5_PAD_BUTTON_DOWN){profilePowerFocus=true;pressed=0;}
            const int max=static_cast<int>(std::min(profileCount,16U));
            if(pressed&(PS5_PAD_BUTTON_LEFT|PS5_PAD_BUTTON_L1))profileSelected=profileSelected?profileSelected-1:static_cast<unsigned>(max);
            if(pressed&(PS5_PAD_BUTTON_RIGHT|PS5_PAD_BUTTON_R1))profileSelected=profileSelected<static_cast<unsigned>(max)?profileSelected+1:0;
            if((pressed&PS5_PAD_BUTTON_OPTIONS)&&profileSelected<profileCount) {
                profileOption=0;profilePin[0]=0;
                if(profileCards[profileSelected].hasPin){profileReturnMode=2;profileMode=1;profileKey=0;}
                else profileMode=2;
            }
            if((pressed&PS5_PAD_BUTTON_CROSS)&&profileSelected==profileCount&&profileCount<16&&profileStore) {
                char name[65];std::string id;std::snprintf(name,sizeof(name),"Player %u",profileCount+1);
                if(profileStore->create(name,"",id)){refreshProfileCards();profileSelected=profileCount?profileCount-1:0;queueProfileSelection(profileSelected);}
                else std::snprintf(profileMessage,sizeof(profileMessage),"Could not add profile");
            } else if((pressed&PS5_PAD_BUTTON_CROSS)&&profileSelected<profileCount) {
                if(profileCards[profileSelected].hasPin){profileMode=1;profileReturnMode=0;profileKey=0;profilePin[0]=0;}
                else queueProfileSelection(profileSelected);
            }
        } else if(profileMode==1||profileMode==3) {
            const auto finishPin=[&] {
                if(std::strlen(profilePin)!=4||profileSelected>=profileCount)return;
                if(profileMode==1) {
                    if(profileStore&&profileStore->verifyPin(profileCards[profileSelected].id,profilePin)) {
                        profilePin[0]=0;
                        if(profileReturnMode==2){profileMode=2;profileReturnMode=0;}else queueProfileSelection(profileSelected);
                    } else {profilePin[0]=0;std::snprintf(profileMessage,sizeof(profileMessage),"Incorrect PIN");}
                } else {
                    if(profileStore&&profileStore->setPin(profileCards[profileSelected].id,profilePin)) {refreshProfileCards();std::snprintf(profileMessage,sizeof(profileMessage),"PIN saved");profileMode=2;}
                    else std::snprintf(profileMessage,sizeof(profileMessage),"Could not save PIN");
                    profilePin[0]=0;
                }
            };
            // One button per digit, laid out as the on-screen keypad shows it; Circle deletes,
            // and the fourth digit submits after a short beat so its star is seen.
            constexpr std::pair<unsigned,char> keypad[]={
                {PS5_PAD_BUTTON_LEFT,'1'},{PS5_PAD_BUTTON_UP,'2'},{PS5_PAD_BUTTON_RIGHT,'3'},{PS5_PAD_BUTTON_DOWN,'4'},
                {PS5_PAD_BUTTON_R1,'5'},{PS5_PAD_BUTTON_R2,'6'},{PS5_PAD_BUTTON_L1,'7'},{PS5_PAD_BUTTON_L2,'8'},
                {PS5_PAD_BUTTON_TRIANGLE,'9'},{PS5_PAD_BUTTON_SQUARE,'0'}};
            for(const auto& [button,digit]:keypad) {
                const auto n=std::strlen(profilePin);
                if((pressed&button)&&n<4){profilePin[n]=digit;profilePin[n+1]=0;profileMessage[0]=0;}
            }
            if(std::strlen(profilePin)!=4)profilePinDueUs=0;
            else if(!profilePinDueUs)profilePinDueUs=now+180000;
            else if(now>=profilePinDueUs){profilePinDueUs=0;finishPin();}
        } else if(profileMode==2) {
            const bool hasPin=profileCards[profileSelected].hasPin;
            const unsigned count=hasPin?4:3;
            if(pressed&PS5_PAD_BUTTON_UP)profileOption=profileOption?profileOption-1:count-1;
            if(pressed&PS5_PAD_BUTTON_DOWN)profileOption=(profileOption+1)%count;
            if(pressed&PS5_PAD_BUTTON_CROSS) {
                const unsigned option=hasPin?profileOption:(profileOption==0?0:profileOption+1);
                if(option==0){profileMode=3;profilePin[0]=0;profileKey=0;}
                else if(option==1&&hasPin){if(profileStore&&profileStore->setPin(profileCards[profileSelected].id,"")){refreshProfileCards();std::snprintf(profileMessage,sizeof(profileMessage),"PIN removed");}else std::snprintf(profileMessage,sizeof(profileMessage),"Could not remove PIN");}
                else if(option==(hasPin?2:1)) {
#ifdef OPENNOW_PS4
                    if(opennow::ps4hid::imeOpen(u"Rename profile",profileCards[profileSelected].name,false))imeTarget=ImeTarget::profileName;
                    else std::snprintf(profileMessage,sizeof(profileMessage),"Rename keyboard unavailable");
#else
                    std::snprintf(profileMessage,sizeof(profileMessage),"Rename is available on PS4 keyboard");
#endif
                } else profileMode=4;
            }
        } else if(profileMode==4&&(pressed&PS5_PAD_BUTTON_CROSS)) {
            pthread_mutex_lock(&viewMutex);const bool active=std::strcmp(activeProfileId,profileCards[profileSelected].id)==0;pthread_mutex_unlock(&viewMutex);
            if(active)std::snprintf(profileMessage,sizeof(profileMessage),"Switch to another profile before deleting this one");
            else if(profileStore&&profileStore->remove(profileCards[profileSelected].id)){refreshProfileCards();profileSelected=std::min(profileSelected,profileCount?profileCount-1:0);std::snprintf(profileMessage,sizeof(profileMessage),"Profile deleted");profileMode=0;}
            else std::snprintf(profileMessage,sizeof(profileMessage),"Could not delete profile");
        }
        pressed=0;
    }
    if(screen==Screen::welcome) {
        if(pressed&(PS5_PAD_BUTTON_CROSS|PS5_PAD_BUTTON_CIRCLE)) {
            if(profileStore)profileStore->markWelcomeSeen(welcomeProfileId);
            welcomePending=false;pressed=0;
        }
    } else if(screen==Screen::updateNotice) {
        if(pressed&(PS5_PAD_BUTTON_CROSS|PS5_PAD_BUTTON_CIRCLE|PS5_PAD_BUTTON_SQUARE)) {
            if(pressed&PS5_PAD_BUTTON_SQUARE)setUpdateNotifications(false);
            std::snprintf(dismissedUpdateVersion,sizeof(dismissedUpdateVersion),"%s",shownUpdateVersion);
            updateNoticeDismissed=true;pressed=0;
        }
    } else if(searchInput.open) {
        if(pressed&PS5_PAD_BUTTON_LEFT)searchInput.move(-1,0);
        if(pressed&PS5_PAD_BUTTON_RIGHT)searchInput.move(1,0);
        if(pressed&PS5_PAD_BUTTON_UP)searchInput.move(0,-1);
        if(pressed&PS5_PAD_BUTTON_DOWN)searchInput.move(0,1);
        if(pressed&PS5_PAD_BUTTON_CROSS)searchInput.append();
        if(pressed&PS5_PAD_BUTTON_SQUARE)searchInput.erase();
        if(pressed&PS5_PAD_BUTTON_TRIANGLE)searchInput.text[0]=0;
#ifdef OPENNOW_PS4
        if((pressed&PS5_PAD_BUTTON_R1)&&opennow::ps4hid::imeOpen(u"Search games",searchInput.text,true))imeTarget=ImeTarget::search;
#endif
        if(pressed&PS5_PAD_BUTTON_CIRCLE)searchInput.open=false;
        else if(pressed&PS5_PAD_BUTTON_OPTIONS) {
            pthread_mutex_lock(&viewMutex);std::memcpy(pendingSearch,searchInput.text,sizeof(pendingSearch));pthread_mutex_unlock(&viewMutex);
            std::memcpy(shownSearch,searchInput.text,sizeof(shownSearch));
            browserFor(Section::browse).target=1;
            submit(8,{});searchInput.open=false;section=Section::browse;
        }
        pressed=0;
    } else if(confirmSignOut) {
        if(pressed&PS5_PAD_BUTTON_CROSS){confirmSignOut=false;settingsContent=false;if(activeHttp)activeHttp->cancelled.store(true);submit(11,{});}
        else if(pressed&PS5_PAD_BUTTON_CIRCLE)confirmSignOut=false;
        pressed=0;
    } else if(numberEdit.open()) {
        editField(pressed);pressed=0;
    } else if(confirmFixed) {
        if(pressed&PS5_PAD_BUTTON_CROSS){draft=proposal;adjusted=0;confirmFixed=false;}
        else if(pressed&PS5_PAD_BUTTON_CIRCLE)confirmFixed=false;
        pressed=0;
    } else if(confirmClear) {
        if(pressed&PS5_PAD_BUTTON_CROSS){if(artCache)artCache->requestDiskClear();confirmClear=false;}
        else if(pressed&PS5_PAD_BUTTON_CIRCLE)confirmClear=false;
        pressed=0;
    } else if(screen==Screen::detail&&tile.stage!=opennow::ui::HomeTile::Stage::hidden) {
        if(tile.stage==opennow::ui::HomeTile::Stage::working&&(pressed&PS5_PAD_BUTTON_CIRCLE)&&!tile.cancelling) {
            tileCancel.store(true);
            pthread_mutex_lock(&viewMutex);publishedTile.cancelling=true;++publishedTile.revision;pthread_mutex_unlock(&viewMutex);
        } else if(tile.stage==opennow::ui::HomeTile::Stage::done&&(pressed&(PS5_PAD_BUTTON_CROSS|PS5_PAD_BUTTON_CIRCLE)))publishTile({});
        pressed=0;
    } else if(detailOpen&&(pressed&PS5_PAD_BUTTON_CIRCLE)) {
        detailOpen=false;
        if(homeReturn){section=Section::recent;homeReturn=false;}
        pressed&=~PS5_PAD_BUTTON_CIRCLE;
    } else if(screen==Screen::settings&&settingsContent&&(pressed&PS5_PAD_BUTTON_CIRCLE)) {
        settingsContent=false;pressed&=~PS5_PAD_BUTTON_CIRCLE;
    } else if(screen==Screen::streamEnded&&(pressed&PS5_PAD_BUTTON_CIRCLE)) {
        submit(19,{});pressed=0;
    } else if(screen==Screen::launchFailed&&(pressed&PS5_PAD_BUTTON_CIRCLE)) {
        submit(19,{});pressed&=~PS5_PAD_BUTTON_CIRCLE;
    } else if(topLevel&&screen!=Screen::profiles&&section!=Section::library&&(pressed&PS5_PAD_BUTTON_CIRCLE)) {
        section=Section::library;pressed=0;
    } else if(topLevel&&screen!=Screen::settings&&screen!=Screen::profiles&&(pressed&PS5_PAD_BUTTON_TRIANGLE)) {
        searchInput.open=true;section=Section::browse;pressed=0;
    }
    if(sessionOwned&&!streaming&&screen==Screen::cleanupFailed&&(pressed&PS5_PAD_BUTTON_CROSS)) {
        submit(22,{});pressed=0;
    } else if (v.state==State::authenticated&&(streaming||sessionOwned||cv.state==CloudState::starting||cv.state==CloudState::queued||
        cv.state==CloudState::ready||cv.state==CloudState::failed)&&(endCombo
#ifdef OPENNOW_PS4
        ||(streaming&&shortcutEdge)
#endif
        ) && activeHttp) {
        activeHttp->cancelled.store(true);submit(2,{});pressed&=~PS5_PAD_BUTTON_TOUCH_PAD;
    } else if (!streaming && (pressed&PS5_PAD_BUTTON_CROSS) && v.state!=State::waiting && v.state!=State::requesting && v.state!=State::authenticated) submit(1,{});
    if(v.state==State::authenticated&&!streaming&&!sessionOwned&&pressed) {
        if(screen==Screen::streamEnded) {
            if((pressed&PS5_PAD_BUTTON_CROSS)&&hasLastLaunch)submit(5,lastLaunch);
            else if(pressed&PS5_PAD_BUTTON_SQUARE)submit(15,{});
        } else if(screen==Screen::launchFailed) {
            if(pressed&PS5_PAD_BUTTON_CROSS) {
                if(std::strstr(cv.message,"HTTP 401")||std::strstr(cv.message,"HTTP 403"))submit(15,{});
                else if(hasLastLaunch)submit(5,lastLaunch);
                else submit(15,{});
            }
        } else if(screen==Screen::detail) {
            const auto& view=opennow::ui::catalogFor(detailSection,cv,lv,rv);
            Browser& b=browserFor(detailSection);
            if((pressed&PS5_PAD_BUTTON_UP)&&detailChoice>0)--detailChoice;
            if((pressed&PS5_PAD_BUTTON_DOWN)&&detailChoice+1<choiceCount)++detailChoice;
            if(pressed&PS5_PAD_BUTTON_L1)detailChoice=(detailChoice+1)%choiceCount;
            unsigned siblings[16];
            const unsigned siblingCount=opennow::ui::storeSiblings(view,b.focus,siblings,16);
            for(unsigned i=0;i<siblingCount;++i)if(siblings[i]==b.focus) {
                if((pressed&PS5_PAD_BUTTON_LEFT)&&i>0)b.focus=siblings[i-1];
                else if((pressed&PS5_PAD_BUTTON_RIGHT)&&i+1<siblingCount)b.focus=siblings[i+1];
                break;
            }
            if(pressed&PS5_PAD_BUTTON_CROSS)launchFocused(detailSection,view,choices[detailChoice]);
            else if((pressed&PS5_PAD_BUTTON_TRIANGLE)&&detailAction&&!tileRunning.load())beginTile(detailSection,b.focus);
        } else if(topLevel) {
            const bool nextTab=(pressed&PS5_PAD_BUTTON_R1)!=0,previousTab=(pressed&PS5_PAD_BUTTON_L1)!=0;
            if(nextTab!=previousTab&&!settingsContent) {
                section=adjacentSection(section,nextTab?1:-1);
                if(section==Section::accounts)refreshProfileCards();
                if(section!=Section::settings&&section!=Section::accounts) {
                    const auto& view=opennow::ui::catalogFor(section,cv,lv,rv);
                    if(view.state==CloudState::idle&&!view.count)requestPage(section,0,1);
                }
            } else if(screen==Screen::settings) {
                const unsigned rows=opennow::ui::settingsRows(settingsPane);
                if(!settingsContent) {
                    const int pane=static_cast<int>(settingsPane);
                    // The hidden About slot is stepped over.
                    constexpr int about=static_cast<int>(SettingsPane::about);
                    if(pressed&PS5_PAD_BUTTON_UP)settingsPane=static_cast<SettingsPane>(std::max(pane-1==about?pane-2:pane-1,0));
                    if(pressed&PS5_PAD_BUTTON_DOWN)settingsPane=static_cast<SettingsPane>(std::min(pane+1==about?pane+2:pane+1,static_cast<int>(opennow::ui::settingsPanes)-1));
                    if((pressed&(PS5_PAD_BUTTON_RIGHT|PS5_PAD_BUTTON_CROSS))&&rows){settingsContent=true;settingsRow=0;}
                } else {
                    if((pressed&PS5_PAD_BUTTON_UP)&&settingsRow>0)--settingsRow;
                    if((pressed&PS5_PAD_BUTTON_DOWN)&&settingsRow+1<rows)++settingsRow;
                    if(settingsPane==SettingsPane::stream)editStream(pressed,caps);
                    else if(settingsPane==SettingsPane::controller) {
                        using opennow::ui::ControllerRow;
                        const auto row=static_cast<ControllerRow>(settingsRow);
                        const int direction=(pressed&PS5_PAD_BUTTON_RIGHT)?1:(pressed&PS5_PAD_BUTTON_LEFT)?-1:0;
                        if(direction)draft=opennow::ui::stepController(draft,row,direction);
                        if((pressed&PS5_PAD_BUTTON_CROSS)&&row==ControllerRow::persistGameSettings)draft.persist_game_settings=!draft.persist_game_settings;
#ifdef OPENNOW_PS4
                        if(row==ControllerRow::count) {
                            if(pressed&PS5_PAD_BUTTON_CROSS){shortcutRecording=1;shortcutNote[0]=0;pressed=0;}
                            else if(pressed&PS5_PAD_BUTTON_TRIANGLE){saveEndShortcut(defaultEndShortcut);std::snprintf(shortcutNote,sizeof(shortcutNote),"Back to L1 + L2 + L3 + R1 + R2 + R3.");pressed=0;}
                        }
#endif
                        draftCommands(pressed);
                    } else if(settingsPane==SettingsPane::language) {
                        if(settingsRow==0&&(pressed&(PS5_PAD_BUTTON_LEFT|PS5_PAD_BUTTON_RIGHT|PS5_PAD_BUTTON_CROSS)))
                            setLanguage((pressed&PS5_PAD_BUTTON_LEFT)?false:(pressed&PS5_PAD_BUTTON_RIGHT)?true:!languageArabic);
                    } else if(settingsPane==SettingsPane::network) {
                        if(settingsRow==0&&(pressed&(PS5_PAD_BUTTON_LEFT|PS5_PAD_BUTTON_RIGHT|PS5_PAD_BUTTON_CROSS))) {
                            unsigned selected=0;
                            for(unsigned i=0;i<network.count;++i)if(!std::strcmp(network.preferred,network.names[i]))selected=i+1;
                            const unsigned count=network.count+1;
                            selected=(selected+((pressed&PS5_PAD_BUTTON_LEFT)?count-1:1))%count;
                            Request request;
                            if(selected)std::snprintf(request.region,sizeof(request.region),"%s",network.names[selected-1]);
                            std::snprintf(pendingRegion,sizeof(pendingRegion),"%s",request.region);
                            regionPending=true;request.regionRequest=++regionSequence;
                            submit(20,request);
                        }
                        if(settingsRow==1&&(pressed&PS5_PAD_BUTTON_CROSS)&&!regionPending)submit(21,{});
                        if(settingsRow==1&&(pressed&PS5_PAD_BUTTON_LEFT))settingsContent=false;
                    } else if(settingsPane==SettingsPane::cache) {
                        if(settingsRow==0&&(pressed&(PS5_PAD_BUTTON_LEFT|PS5_PAD_BUTTON_RIGHT)))setArtwork(pressed&PS5_PAD_BUTTON_RIGHT);
                        if(settingsRow==0&&(pressed&PS5_PAD_BUTTON_CROSS))setArtwork(!artworkWanted);
                        const auto disk=artCache?artCache->diskStats():opennow::art::DiskStats{};
                        if(settingsRow==1&&(pressed&PS5_PAD_BUTTON_CROSS)&&artCache&&!disk.busy&&(!disk.available||disk.count))confirmClear=true;
                        if((pressed&PS5_PAD_BUTTON_LEFT)&&settingsRow==1)settingsContent=false;
#ifdef OPENNOW_PS4
                        if(settingsRow==2&&(pressed&PS5_PAD_BUTTON_RIGHT))setPerfLog(true);
                        if(settingsRow==2&&(pressed&PS5_PAD_BUTTON_CROSS))setPerfLog(!perfLogWanted);
                        if(settingsRow==2&&(pressed&PS5_PAD_BUTTON_LEFT)){if(perfLogWanted)setPerfLog(false);else settingsContent=false;}
                        if(settingsRow==3&&(pressed&PS5_PAD_BUTTON_RIGHT))setVideoStats(true);
                        if(settingsRow==3&&(pressed&PS5_PAD_BUTTON_CROSS))setVideoStats(!videoStatsWanted);
                        if(settingsRow==3&&(pressed&PS5_PAD_BUTTON_LEFT)){if(videoStatsWanted)setVideoStats(false);else settingsContent=false;}
#endif
#ifdef OPENNOW_PS4
                    } else if(settingsPane==SettingsPane::display) {
                        if(pressed&PS5_PAD_BUTTON_RIGHT)setGpuDraw(true);
                        if(pressed&PS5_PAD_BUTTON_CROSS)setGpuDraw(!gpuDrawWanted);
                        if(pressed&PS5_PAD_BUTTON_LEFT){if(gpuDrawWanted)setGpuDraw(false);else settingsContent=false;}
#endif
                    } else if(settingsPane==SettingsPane::account) {
                        if(settingsRow==0&&(pressed&(PS5_PAD_BUTTON_LEFT|PS5_PAD_BUTTON_RIGHT|PS5_PAD_BUTTON_CROSS))) {
                            const bool wanted=(pressed&PS5_PAD_BUTTON_LEFT)?false:(pressed&PS5_PAD_BUTTON_RIGHT)?true:!updateNotificationsWanted.load();
                            setUpdateNotifications(wanted);
                        }
                        if(settingsRow==1&&(pressed&PS5_PAD_BUTTON_CROSS))confirmSignOut=true;
                        if(settingsRow==1&&(pressed&PS5_PAD_BUTTON_LEFT))settingsContent=false;
                    } else {
                        if(pressed&PS5_PAD_BUTTON_LEFT)settingsContent=false;
                    }
                }
            } else if(section==Section::recent) {
                // Home shelves: Up/Down moves between Hero, Recently Played, Favorites
                // and Library; Left/Right moves inside the focused shelf.
                const unsigned counts[4]={rv.count?rv.count:lv.count,rv.count,fv.count,lv.count};
                const auto findLibrary=[&](const opennow::Game& game)->unsigned {
                    for(unsigned i=0;i<lv.count;++i)if(!std::strcmp(lv.games[i].id,game.id))return i;
                    return lv.count;
                };
                const auto selectedGame=[&](Section& target,unsigned& index)->const opennow::Game* {
                    target=Section::library;index=0;
                    if(homeRow==1||homeRow==0) {
                        if(rv.count){target=Section::recent;index=std::min(homeColumns[homeRow],rv.count-1);return &rv.games[index];}
                        if(homeRow==0&&lv.count){index=std::min(homeColumns[0],lv.count-1);return &lv.games[index];}
                        return nullptr;
                    }
                    if(homeRow==2) {
                        if(!fv.count)return nullptr;
                        const opennow::Game& favorite=fv.games[std::min(homeColumns[2],fv.count-1)];
                        index=findLibrary(favorite);
                        if(index<lv.count)return &lv.games[index];
                        for(unsigned i=0;i<rv.count;++i)if(!std::strcmp(rv.games[i].id,favorite.id)){target=Section::recent;index=i;return &rv.games[i];}
                        return nullptr;
                    }
                    if(!lv.count)return nullptr;
                    index=std::min(homeColumns[3],lv.count-1);
                    return &lv.games[index];
                };
                if(pressed&PS5_PAD_BUTTON_UP)homeRow=(homeRow+3)%4;
                if(pressed&PS5_PAD_BUTTON_DOWN)homeRow=(homeRow+1)%4;
                const unsigned columns=counts[homeRow];
                if(columns&&(pressed&(PS5_PAD_BUTTON_LEFT|PS5_PAD_BUTTON_RIGHT))) {
                    if(pressed&PS5_PAD_BUTTON_RIGHT)homeColumns[homeRow]=(homeColumns[homeRow]+1)%columns;
                    else homeColumns[homeRow]=homeColumns[homeRow]?homeColumns[homeRow]-1:columns-1;
                }
                Section target=Section::library;unsigned index=0;
                const opennow::Game* selected=selectedGame(target,index);
                if(selected&&(pressed&PS5_PAD_BUTTON_CROSS)) {
                    detailSection=target;
                    Browser& browser=browserFor(target);
                    const auto& selectedView=opennow::ui::catalogFor(target,cv,lv,rv);
                    browser.focus=index;browser.revision=selectedView.revision;browser.target=0;browser.pending=-1;
                    std::snprintf(browser.id,sizeof(browser.id),"%s",selected->id);
                    detailOpen=true;detailChoice=0;homeReturn=true;
                }
                if(selected&&(pressed&PS5_PAD_BUTTON_SQUARE))toggleFavorite(*selected);
            } else {
                const auto& view=opennow::ui::catalogFor(section,cv,lv,rv);
                Browser& b=browserFor(section);
                const unsigned columns=opennow::ui::gridColumns(section);
                if(view.state==CloudState::catalog&&view.count) {
                    const unsigned rows=(view.count+columns-1)/columns;
                    if(pressed&PS5_PAD_BUTTON_LEFT){if(b.focus>0)--b.focus;else if(!view.mergedCatalog&&view.page>0)requestPage(section,view.page-1,2,-1);}
                    if(pressed&PS5_PAD_BUTTON_RIGHT){if(b.focus+1<view.count)++b.focus;else if(view.hasNext)requestPage(section,view.page+1,1);}
                    if(pressed&PS5_PAD_BUTTON_UP){if(b.focus>=columns)b.focus-=columns;else if(!view.mergedCatalog&&view.page>0)requestPage(section,view.page-1,2,-1);}
                    if(pressed&PS5_PAD_BUTTON_DOWN){
                        if(b.focus/columns+1<rows)b.focus=std::min(b.focus+columns,view.count-1);
                        else if(view.hasNext)requestPage(section,view.page+1,1);
                    }
                    if(pressed&PS5_PAD_BUTTON_CROSS){detailOpen=true;detailSection=section;detailChoice=0;}
                } else if(pressed&PS5_PAD_BUTTON_CROSS) {
                    if(view.state==CloudState::failed&&std::strstr(view.message,"HTTP 401"))submit(15,{});
                    else if(view.state==CloudState::failed)requestPage(section,b.pending>=0?static_cast<unsigned>(b.pending):view.page,view.count?1:0);
                    else if(screen==Screen::catalogEmpty&&view.hasNext)requestPage(section,view.page+1,1);
                    else if(screen==Screen::catalogEmpty&&section==Section::library) {
                        section=Section::browse;
                        if(cv.state==CloudState::idle&&!cv.count)requestPage(Section::browse,0,1);
                    }
                }
                if((pressed&PS5_PAD_BUTTON_SQUARE)&&view.state!=CloudState::loading)requestPage(section,0,0);
            }
        }
    }
    screen=keyboard.open?Screen::keyboard:startupIntro.load()?Screen::intro:profileChooser.load()?Screen::profiles:screenNow();
    if(confirmSignOut&&screen!=Screen::settings)confirmSignOut=false;
    const bool overlay=streaming&&(keyboard.open||launcher.active);
    static bool previousOverlay=false,previousOverlayReady=false,previousStreaming=false;
    const bool overlayChanged=overlay&&(input||!previousOverlay||previousOverlayReady!=inputReady);
    [[maybe_unused]] const bool overlayClosed=previousOverlay&&!overlay;
    previousOverlay=overlay;previousOverlayReady=inputReady;
#ifdef OPENNOW_PS4
    // Decoding = Hardware, but the PS4's decoder didn't open (or the hwdec.try guard skipped it, or it
    // failed mid-stream): FFmpeg decodes instead. Media::start runs inside Stream::start, so this holds
    // from the first published streaming frame. Shown in the overlay and on the connecting screen, and
    // over the picture for 8 s once video runs in software. HEVC has no software decoder: when the Pro's
    // decoder didn't open at launch, H.264 streams instead (hevcFallback); when it stops mid-stream,
    // the picture stops and the note says what to change.
    const bool softwareFallback=streaming&&launch.mode==opennow::VideoMode::h264Hardware&&!media.ps4Hardware();
    const bool hevcStopped=streaming&&launch.tenBit()&&!media.ps4Hardware();
    const char* streamNote=hevcStopped?"HEVC decoder stopped \xC2\xB7 choose H.264 in Settings > Streaming":
        softwareFallback?(hevcFallback?"HEVC decoder unavailable \xC2\xB7 decoding H.264 in software":"Hardware decoder unavailable \xC2\xB7 decoding in software"):
        streaming&&hevcFallback?"HEVC decoder unavailable \xC2\xB7 streaming H.264":nullptr;
    static std::uint64_t fallbackSeen=0;
    if(!streamNote)fallbackSeen=0;
    else if(!fallbackSeen&&media.frames.load())fallbackSeen=now;
    const bool noteOverVideo=fallbackSeen&&now-fallbackSeen<8000000;
    const opennow::ui::Overlay overlayModel{keyboard,launcher.active,launcher.speed,inputReady,network.server,streamNote};
#else
    const opennow::ui::Overlay overlayModel{keyboard,launcher.active,launcher.speed,inputReady,network.server};
#endif
#ifdef OPENNOW_PS4
    // GPU presentation (stream/ps4_gpu_presenter.cpp): what the canvas holds over the video (0 nothing,
    // 1 the overlay, 2 the stream note) and what the last frame showed (-1: a whole interface frame).
    static int canvasLayer=0,shownLayer=-1;
    static std::uint64_t layerAt=0;
#endif
#ifndef OPENNOW_HOST_PREVIEW
    if(streaming!=previousStreaming){
        opennow::gpu::invalidateVideo();previousStreaming=streaming;
#ifdef OPENNOW_PS4
        opennow::ps4gpu::setVideo({});   // never the last stream's picture at the next one's start
#endif
    }
#ifdef OPENNOW_PS4
    if(streaming&&media.frames.load()&&media.gpuVideo()&&opennow::ps4gpu::active()) {
        // The GPU draws the picture (Media::draw hands it the newest one). The canvas holds only what
        // goes over it, premultiplied, transparent elsewhere; nothing is composited without a layer.
        const int layer=overlay?1:noteOverVideo?2:0;
        const bool fresh=media.draw(c,false);
        // The overlay again when it changes and, for its live parts, ten times a second.
        const bool redrawLayer=layer&&(layer!=canvasLayer||overlayChanged||(layer==1&&now-layerAt>=100000));
        if(!fresh&&!redrawLayer&&layer==shownLayer)return false;
        if(redrawLayer) {
            c.clear(static_cast<ps5::demo::Color>(0));
            if(layer==1)opennow::ui::renderOverlay(c,overlayModel);else opennow::ui::renderStreamNote(c,streamNote);
            canvasLayer=layer;layerAt=now;
        }
        opennow::ps4gpu::setLayer(layer?opennow::ps4gpu::Layer::overlay:opennow::ps4gpu::Layer::none);
        shownLayer=layer;
        return true;
    }
#endif
    if(streaming&&media.frames.load()) {
        const bool hardware=media.hardwareVideo();
        if(hardware)opennow::gpu::setOverlay(overlay,overlayChanged);
        const bool pending=hardware&&opennow::gpu::overlayPending();
        if(!media.draw(c,overlayChanged||overlayClosed||pending)&&!pending)return false;
        if(overlay&&(!hardware||overlayChanged)) {
            if(hardware)c.clear(static_cast<ps5::demo::Color>(0));
            opennow::ui::renderOverlay(c,overlayModel);
        }
#ifdef OPENNOW_PS4
        if(!overlay&&noteOverVideo)opennow::ui::renderStreamNote(c,streamNote);
#endif
        return true;
    }
#else
    previousStreaming=streaming;
    if(streaming&&previewVideo) {
        previewVideoFrame(c);
        if(overlay)opennow::ui::renderOverlay(c,overlayModel);
        return true;
    }
#endif
    static CloudUiStamp previousCloud,previousLibrary,previousRecent,previousFavorites;
    static opennow::View previous;
    static opennow::StreamSettings previousDefaults,previousLaunch;
    static unsigned previousArt=~0U,previousTile=~0U;
    static opennow::ui::SettingsInfo previousSettings;
    static opennow::ui::AudioInfo previousAudio;
    static opennow::NetworkView previousNetwork;
    static opennow::art::DiskStats previousDisk;
    static bool first=true,previousReady=false,previousKeyboard=false;
    static bool previousUpdateReady=false,previousUpdateNotifications=true;
    static char previousUpdateVersion[sizeof(updateVersion)]{},previousUpdateNotes[sizeof(updateNotes)]{};
    static opennow::ui::Motion uiMotion;
    const unsigned artGeneration=artCache?artCache->generation():0;
    const auto disk=artCache?artCache->diskStats():opennow::art::DiskStats{};
    const bool diskShown=screen==Screen::settings&&settingsPane==SettingsPane::cache;
    const bool diskSame=!diskShown||(disk.enabled==previousDisk.enabled&&disk.available==previousDisk.available&&disk.busy==previousDisk.busy&&
                                     disk.bytes==previousDisk.bytes&&disk.count==previousDisk.count&&disk.error==previousDisk.error);
#ifdef OPENNOW_PS4
    static const char* previousNote=nullptr;static bool previousUnplayable=false;
    // (after a GPU-drawn stream frame the canvas holds the overlay, not this screen: draw it whole)
    const bool noteSame=previousNote==streamNote&&previousUnplayable==unplayable&&shownLayer<0;
    previousNote=streamNote;previousUnplayable=unplayable;
#else
    constexpr bool noteSame=true;
#endif
    if(!first&&!input&&noteSame&&!uiMotion.animating()&&artGeneration==previousArt&&std::memcmp(&previous,&v,sizeof(v))==0&&
       previousCloud.matches(cv)&&previousLibrary.matches(lv)&&previousRecent.matches(rv)&&previousFavorites.matches(fv)&&
       previousDefaults==defaults&&previousLaunch==launch&&std::memcmp(&previousSettings,&settings,sizeof(settings))==0&&previousAudio==audio&&
       previousReady==inputReady&&previousKeyboard==keyboard.open&&diskSame&&previousTile==tile.revision&&
       std::memcmp(&previousNetwork,&network,sizeof(network))==0&&previousUpdateReady==updateReady&&
       previousUpdateNotifications==updateNotificationsWanted.load()&&
       !std::strcmp(previousUpdateVersion,shownUpdateVersion)&&!std::strcmp(previousUpdateNotes,shownUpdateNotes))
        return false;
    first=false;previous=v;previousCloud.capture(cv);previousLibrary.capture(lv);previousRecent.capture(rv);previousFavorites.capture(fv);previousDefaults=defaults;previousLaunch=launch;previousDisk=disk;
    previousSettings=settings;previousAudio=audio;previousArt=artGeneration;previousTile=tile.revision;previousReady=inputReady;previousKeyboard=keyboard.open;
    previousNetwork=network;
    previousUpdateReady=updateReady;previousUpdateNotifications=updateNotificationsWanted.load();
    std::snprintf(previousUpdateVersion,sizeof(previousUpdateVersion),"%s",shownUpdateVersion);
    std::snprintf(previousUpdateNotes,sizeof(previousUpdateNotes),"%s",shownUpdateNotes);
#ifndef OPENNOW_HOST_PREVIEW
    const char* output=opennow::gpu::outputLabel();
#else
    const char* output="Host preview \xC2\xB7 no video output";
#endif
    const Section shownSection=screen==Screen::detail?detailSection:section;
    uiMotion.advance(now);
#ifdef OPENNOW_PS4
    opennow::ps4gpu::setLayer(opennow::ps4gpu::Layer::screen);canvasLayer=0;shownLayer=-1;
#endif
    opennow::ui::Model model{screen,shownSection,v,cv,lv,rv,defaults,launch,choices,choiceCount,detailChoice,
        browserFor(shownSection).focus,searchInput,shownSearch,output,streaming,settingsPane,settingsContent,settingsRow,confirmSignOut,
        settings,artCache,++artFrame,keyboard,inputReady,draft,caps,acceptSettings(draft),adjusted,numberEdit,
        numberEdit.open()&&acceptSettings(opennow::ui::applyEdit(numberEdit,draft)),disk,artworkWanted,confirmClear,proposal,confirmFixed,audio,detailAction,tile,&uiMotion,&network
#ifdef OPENNOW_PS4
        ,perfLogWanted,endShortcut,shortcutRecording,shortcutNote,streamNote,unplayable,videoStatsWanted,gpuDrawWanted,
        opennow::ps4gpu::status()
#else
        ,false,0,0,"",nullptr,false,true,true,""
#endif
        ,languageArabic
        ,profileCards,profileCount,profileSelected,profileMode,static_cast<unsigned>(std::strlen(profilePin)),profileOption,profileKey,profileMessage
        };
    if(startupIntroLeaveUs)model.introLeave=std::min(1.0f,static_cast<float>(now-startupIntroLeaveUs)/static_cast<float>(startupLeaveUs));
    model.powerFocus=profilePowerFocus;
    if(screen==Screen::profiles)model.clock=clockLabel();
    model.favorites=&fv;
    model.homeRow=homeRow;
    for(unsigned i=0;i<4;++i)model.homeCol[i]=homeColumns[i];
    model.homeReturn=homeReturn;
    model.updateNotifications=updateNotificationsWanted.load();
    model.updateAvailable=updateReady;
    model.updateVersion=shownUpdateVersion;
    model.updateNotes=shownUpdateNotes;
    model.updateUrl=shownUpdateUrl;
    opennow::ui::render(c,model);
    return true;
}
#ifdef OPENNOW_HOST_PREVIEW
bool previewFetch(void*,const char* url,unsigned char* buffer,std::size_t capacity,std::size_t& size,const std::atomic_bool&) noexcept {
    size=0;
    const char* apps=std::strstr(url,"/apps/");
    if(!apps)return false;
    char name[256];
    const int prefix=std::snprintf(name,sizeof(name),"build/preview-art/");
    std::snprintf(name+prefix,sizeof(name)-prefix,"%s",apps+6);
    for(char* p=name+prefix;*p;++p)if(*p=='/'||*p==';'||*p=='=')*p='_';
    FILE* file=std::fopen(name,"rb");
    if(!file)return false;
    size=std::fread(buffer,1,capacity,file);
    const bool ok=size>0&&size<capacity;
    std::fclose(file);
    return ok;
}
#endif
}
int main(int argc,char** argv) {
    publishedRecent.state=CloudState::catalog;publishedRecent.revision=1;
    publishedFavorites.state=CloudState::catalog;publishedFavorites.revision=1;
    launchArgs=opennow::forwarder::parseLaunchArgs(argc,argv);
    forwardLaunchMode.store(launchArgs.status!=opennow::forwarder::LaunchArgsStatus::none);
    if(forwardLaunchMode.load())startupIntro.store(false);
#ifdef OPENNOW_HOST_PREVIEW
    const char* scene=std::getenv("OPENNOW_PREVIEW_SCENE");
    const std::string_view name(scene?scene:"library");
    if(name=="intro"||name=="intro-ar")startupIntro.store(true);
    if(name=="intro-ar")languageArabic=true;
    const auto game=[](opennow::CloudView& view,unsigned i,const char* title,const char* store,const char* art,const char* hero,bool owned){
        auto& g=view.games[i];
        std::snprintf(g.id,sizeof(g.id),"%u",100+i);
        std::snprintf(g.title,sizeof(g.title),"%s",title);
        std::snprintf(g.store,sizeof(g.store),"%s",store);
        std::snprintf(g.art,sizeof(g.art),"%s",art);
        std::snprintf(g.hero,sizeof(g.hero),"%s",hero);
        g.owned=owned;
    };
    const char* covers[][4]={
        {"Fallout 3 Game of the Year Edition","EPIC","https://img.nvidiagrid.net/apps/101611411/ZZ/GAME_BOX_ART_01_1f4d5087-b764-4dc8-9b23-5a3e42d8fd4e.jpg","https://img.nvidiagrid.net/apps/101611411/ZZ/HERO_IMAGE_01_7b84d3a8-1e36-4f45-9f82-11de22a0105f.jpg"},
        {"Lords of the Fallen","EPIC","https://img.nvidiagrid.net/apps/101238711/ZZ/GAME_BOX_ART_01_967e038e-78ce-45bf-9d89-adb8c7c7abb1.jpg","https://img.nvidiagrid.net/apps/101238711/ZZ/HERO_IMAGE_01_652bc3b4-bf4a-4531-bdc2-d95acee16d15.jpg"},
        {"MORDHAU","EPIC","https://img.nvidiagrid.net/apps/100886511/ZZ/GAME_BOX_ART_01_69d32e41-2ca2-4bde-bc17-dc819da911dd.jpg","https://img.nvidiagrid.net/apps/100886511/ZZ/HERO_IMAGE_01_505d79e5-ac1d-456a-8909-4d176179aa63.jpg"},
        {"Tower of Fantasy","STEAM","https://img.nvidiagrid.net/apps/102328711/ZZ/GAME_BOX_ART_01_f28bd852-eb9a-4ea6-906d-285b080fb9d6.jpg","https://img.nvidiagrid.net/apps/102328711/ZZ/HERO_IMAGE_01_1d900eb6-5732-4132-96c8-b0cfa5c8fdb7.jpg"}};
    const char* extra[][2]={{"Dungeons II","XBOX"},{"Dungeons II","STEAM"},{"Cyberpunk 2077","STEAM"},{"Hades II","STEAM"},{"Satisfactory","STEAM"},
        {"No Man\xE2\x80\x99s Sky","STEAM"},{"Hogwarts Legacy","EPIC"},{"Clair Obscur: Expedition 33","XBOX"},{"The Witcher 3: Wild Hunt","GOG"},{"Diablo IV","BATTLE.NET"}};
    published.state=State::authenticated;published.sessionSaved=true;
    publishedDefaults=publishedLaunch=opennow::gpu::bestSettings();
    publishedSettings.revision=draftRevision=1;
    draft=publishedDefaults;
    for(unsigned i=0;i<4;++i)game(publishedLibrary,i,covers[i][0],covers[i][1],covers[i][2],covers[i][3],true);
    game(publishedLibrary,4,"Dungeons II","XBOX","https://img.nvidiagrid.net/apps/100000011/ZZ/GAME_BOX_ART_01_preview-missing.jpg","",true);
    game(publishedLibrary,5,"Dungeons II","STEAM","","",true);
    for(unsigned i=0;i<8;++i)game(publishedLibrary,6+i,extra[i][0],extra[i][1],"","",true);
    publishedLibrary.state=CloudState::catalog;publishedLibrary.count=14;publishedLibrary.revision=1;
    for(unsigned i=0;i<4;++i)game(publishedCloud,i,covers[i][0],covers[i][1],covers[i][2],covers[i][3],i==0);
    for(unsigned i=0;i<10;++i)game(publishedCloud,4+i,extra[i][0],extra[i][1],"","",false);
    publishedCloud.state=CloudState::catalog;publishedCloud.count=14;publishedCloud.revision=1;publishedCloud.hasNext=true;
    publishedCloud.current=publishedLibrary.games[0];
    std::snprintf(publishedCloud.message,sizeof(publishedCloud.message),"Choose a game and store");
    if(name.rfind("signin",0)==0) {
        published=opennow::View{};
        if(name=="signin-code") {
            published.state=State::waiting;published.expiresIn=892;
            std::snprintf(published.code,sizeof(published.code),"K7QX-4MZP");
            std::snprintf(published.url,sizeof(published.url),"https://static-login.nvidia.com/service/gfn/pin");
            std::snprintf(published.qrUrl,sizeof(published.qrUrl),"https://static-login.nvidia.com/service/gfn/pin?code=FIXTURE");
        } else if(name=="signin-requesting") {
            published.state=State::requesting;std::snprintf(published.message,sizeof(published.message),"Checking saved NVIDIA login...");
        } else if(name=="signin-failed") {
            published.state=State::failed;std::snprintf(published.message,sizeof(published.message),"Unable to reach NVIDIA (preview fixture: curl error 6)");
        } else if(name=="signin-cleanup-warning"||name=="signin-signout-failed") {
            published.state=State::cancelled;published.canSignOut=name=="signin-signout-failed";
            std::snprintf(published.message,sizeof(published.message),"%s The cloud session may still be running; end it from another client.",
                published.canSignOut?"Could not remove saved login. Try signing out again.":"Signed out.");
        }
    } else if(name=="library-loading") {
        publishedLibrary.clear();publishedLibrary.state=CloudState::loading;
    } else if(name=="library-scanning") {
        publishedLibrary.count=0;publishedLibrary.hasNext=true;publishedLibrary.page=12;
    } else if(name=="library-empty") {
        publishedLibrary.count=0;std::snprintf(publishedLibrary.message,sizeof(publishedLibrary.message),"No games in your library");
    } else if(name=="library-error") {
        publishedLibrary.clear();publishedLibrary.state=CloudState::failed;
        std::snprintf(publishedLibrary.message,sizeof(publishedLibrary.message),"Library request failed (HTTP 503, preview fixture)");
    } else if(name=="library-page-error") {
        publishedLibrary.state=CloudState::failed;publishedLibrary.hasNext=true;
        std::snprintf(publishedLibrary.message,sizeof(publishedLibrary.message),"Library request failed (HTTP 502, preview fixture)");
        browsers[0].focus=5;browsers[0].pending=1;
    } else if(name=="recent"||name=="recent-empty") {
        section=Section::recent;
        if(name=="recent"){
            for(unsigned i=0;i<4;++i)publishedRecent.games[i]=publishedLibrary.games[3-i];
            publishedRecent.count=4;browsers[2].focus=1;
            favoriteIds.clear();favoriteIds.emplace_back(publishedLibrary.games[0].id);favoriteIds.emplace_back(publishedLibrary.games[2].id);
            markFavorites(publishedLibrary);pthread_mutex_lock(&viewMutex);rebuildFavoritesLocked();pthread_mutex_unlock(&viewMutex);
        }
    } else if(name=="browse"||name=="browse-row2"||name=="browse-long") {
        section=Section::browse;
        browsers[1].focus=name=="browse"?1:8;
        if(name=="browse-long") {
            game(publishedCloud,12,"Ultra Long Title: The Definitive Remastered Collector\xE2\x80\x99s Edition With Every Expansion","STEAM","","",false);
            game(publishedCloud,13,"Pok\xC3\xA9mon-free caf\xC3\xA9 \xE6\x97\xA5\xE6\x9C\xAC \xFF bad UTF-8","EPIC GAMES STORE","","",false);
            browsers[1].focus=13;
        }
    } else if(name=="browse-loading-more") {
        section=Section::browse;publishedCloud.state=CloudState::loading;browsers[1].focus=13;browsers[1].target=1;browsers[1].pending=1;
    } else if(name=="search") {
        section=Section::browse;searchInput.open=true;std::snprintf(searchInput.text,sizeof(searchInput.text),"DUNGEONS");searchInput.selected=18;
    } else if(name=="detail"||name=="detail-hardware"||name=="detail-action"||name.rfind("tile-",0)==0) {
        detailOpen=true;detailSection=Section::library;detailChoice=name=="detail-hardware"?2:0;
        previewTileAvailable=name!="detail"&&name!="detail-hardware";
        using Stage=opennow::ui::HomeTile::Stage;
        auto& tile=publishedTile;
        tile.game=publishedLibrary.games[0];
        if(name=="tile-progress"){tile.stage=Stage::working;tile.step="Downloading the background";tile.percent=33;}
        if(name=="tile-success"){tile.stage=Stage::done;tile.ok=true;tile.message="Tile created. Rescan homebrew in ShadowMountPlus.";std::snprintf(tile.titleId,sizeof(tile.titleId),"PPSA99214");}
        if(name=="tile-failure"){tile.stage=Stage::done;tile.error=-2;tile.message="Could not download or write the game's artwork. Check connection and free space.";}
    } else if(name.rfind("settings",0)==0) {
        section=Section::settings;
        publishedSettings.saved=true;
        if(name=="settings-stream"){settingsContent=true;settingsRow=0;}
        if(name.rfind("settings-display",0)==0)settingsPane=SettingsPane::display;
        if(name=="settings-display-negotiated")publishedAudio={2,2,2,false};
        if(name=="settings-account"||name=="settings-signout"){settingsPane=SettingsPane::account;settingsContent=true;}
        if(name=="settings-signout")confirmSignOut=true;
        if(name=="settings-about")settingsPane=SettingsPane::about;
        if(name=="settings-network"||name=="settings-network-error") {
            settingsPane=SettingsPane::network;settingsContent=true;
            publishedNetwork.count=2;
            std::snprintf(publishedNetwork.names[0],opennow::regionNameSize,"EU-WEST");
            std::snprintf(publishedNetwork.names[1],opennow::regionNameSize,"EU-CENTRAL");
            std::snprintf(publishedNetwork.endpoint,sizeof(publishedNetwork.endpoint),"https://eu-west.geforcenow.com/");
            std::snprintf(publishedNetwork.server,sizeof(publishedNetwork.server),"203.0.113.15:48010");
            if(name=="settings-network-error") {
                std::snprintf(publishedNetwork.preferred,sizeof(publishedNetwork.preferred),"EU-WEST");
                std::snprintf(publishedNetwork.error,sizeof(publishedNetwork.error),"Selected region could not be reached. Retry or choose Automatic in Settings > Network");
                publishedNetwork.endpoint[0]=0;
            }
        }
        if(name=="settings-controller"){settingsPane=SettingsPane::controller;settingsContent=true;draft.controller_left_deadzone=8;}
        if(name=="settings-save-error"){settingsContent=true;publishedSettings.saved=false;publishedSettings.saveError=28;}
        using opennow::ui::StreamRow;
        const auto custom=opennow::StreamSettings{2560,1440,90,75000,opennow::VideoMode::hevcMain10HdrHardware,opennow::QualityMode::original,opennow::NetworkPolicy::fixed};
        if(name.rfind("settings-stream-",0)==0){settingsContent=true;draft=custom;}
        if(name=="settings-stream-custom")settingsRow=static_cast<unsigned>(StreamRow::decoding);
        if(name=="settings-stream-software"){const auto before=draft;draft=opennow::ui::withHardware(draft,false,streamCaps());adjusted=opennow::ui::rowCount(opennow::ui::changedRows(before,draft)&~opennow::ui::rowBit(StreamRow::decoding));settingsRow=static_cast<unsigned>(StreamRow::decoding);}
        if(name=="settings-stream-editor"){settingsRow=static_cast<unsigned>(StreamRow::resolution);numberEdit=opennow::ui::beginEdit(StreamRow::resolution,draft);std::memcpy(numberEdit.digits+4,"1081",4);}
        if(name=="settings-stream-unqualified"){draft=opennow::settingsFor(StreamProfile::native_hdr120);settingsRow=static_cast<unsigned>(StreamRow::fps);}
        if(name=="settings-stream-fixed"){draft=opennow::settingsFor(StreamProfile::experimental);proposal=opennow::ui::withHardware(draft,true,streamCaps());proposal.network=opennow::NetworkPolicy::fixed;confirmFixed=true;settingsRow=static_cast<unsigned>(StreamRow::decoding);}
        if(name.rfind("settings-cache",0)==0){settingsPane=SettingsPane::cache;settingsContent=true;settingsRow=1;}
        if(name=="settings-cache-clear")confirmClear=true;
    } else if(name=="profiles"||name=="pin"||name=="login") {
        profileChooser.store(true);
        startupIntro.store(name=="login");
        profileCount=3;profileSelected=1;
        std::snprintf(profileCards[0].id,sizeof(profileCards[0].id),"one");std::snprintf(profileCards[0].name,sizeof(profileCards[0].name),"Dh");
        std::snprintf(profileCards[1].id,sizeof(profileCards[1].id),"two");std::snprintf(profileCards[1].name,sizeof(profileCards[1].name),"Player 2");profileCards[1].hasPin=true;
        std::snprintf(profileCards[2].id,sizeof(profileCards[2].id),"three");std::snprintf(profileCards[2].name,sizeof(profileCards[2].name),"Guest");
        if(name=="pin"){profileMode=1;std::snprintf(profilePin,sizeof(profilePin),"12");}
    } else if(name=="starting") {
        publishedCloud.state=CloudState::starting;
        std::snprintf(publishedCloud.message,sizeof(publishedCloud.message),"Starting cloud session...");
    } else if(name=="queued") {
        publishedCloud.state=CloudState::queued;publishedSession=true;publishedCloud.queuePosition=3;
        std::snprintf(publishedCloud.message,sizeof(publishedCloud.message),"Waiting for server allocation - queue position 3");
    } else if(name=="connecting") {
        publishedCloud.state=CloudState::ready;publishedSession=true;publishedStream=true;
        std::snprintf(publishedCloud.message,sizeof(publishedCloud.message),"Negotiating secure media connection");
    } else if(name.rfind("keyboard",0)==0) {
        publishedCloud.state=CloudState::ready;publishedSession=true;publishedStream=true;publishedInputReady=name!="keyboard-waiting";
        keyboard.show();
        keyboard.selected=33;
        if(name=="keyboard-modifiers"){keyboard.caps=true;keyboard.ctrl=true;keyboard.selected=30;}
    } else if(name.rfind("overlay-",0)==0) {
        publishedCloud.state=CloudState::ready;publishedSession=true;publishedStream=true;publishedInputReady=name!="overlay-waiting";previewVideo=true;
        launcher.active=name!="overlay-keyboard-only";
        if(name=="overlay-keyboard"||name=="overlay-keyboard-only"||name=="overlay-waiting"){keyboard.show();keyboard.selected=33;keyboard.shift=name=="overlay-keyboard";}
    } else if(name=="cleanup-failed") {
        publishedCloud.state=CloudState::failed;publishedSession=true;publishedStreamFailure=true;
        std::snprintf(publishedCloud.message,sizeof(publishedCloud.message),"WebRTC: failed | Cleanup: Unable to stop cloud session");
    } else if(name=="stream-ended") {
        publishedStreamFailure=true;
        std::snprintf(publishedCloud.message,sizeof(publishedCloud.message),"Signaling disconnected; cloud session stopped");
    } else if(name=="launch-failed") {
        publishedCloud.state=CloudState::failed;publishedCloud.launchError=true;
        std::snprintf(publishedCloud.message,sizeof(publishedCloud.message),"INTERNAL_ERROR_STATUS (statusCode 4, preview fixture)");
    }
    browsers[0].revision=publishedLibrary.revision;browsers[1].revision=publishedCloud.revision;browsers[2].revision=publishedRecent.revision;
    static opennow::art::Cache cache(previewFetch,nullptr,"build/preview-cache");
    artCache=&cache;
    if(name=="settings-cache-off"){artworkWanted=false;cache.setDiskEnabled(false);}
    const auto& primed=opennow::ui::catalogFor(section==Section::settings?Section::library:section,publishedCloud,publishedLibrary,publishedRecent);
    for(unsigned i=0;i<primed.count;++i) {
        cache.want(primed.games[i].art,opennow::art::Kind::tile,1);
        cache.want(primed.games[i].hero,opennow::art::Kind::hero,1);
    }
    if(name!="library-art-loading")while(cache.step()){}
    if(name.rfind("settings-cache",0)==0) {
        for(unsigned i=0;i<4;++i){cache.want(covers[i][2],opennow::art::Kind::tile,2);cache.want(covers[i][3],opennow::art::Kind::hero,2);}
        while(cache.step()){}
    }
    const char* frames=std::getenv("OPENNOW_PREVIEW_FRAMES");
    if(const char* hz=std::getenv("OPENNOW_PREVIEW_HZ"))previewHz=std::max(1UL,std::strtoul(hz,nullptr,10));
    parsePreviewScript(std::getenv("OPENNOW_PREVIEW_INPUT"));
    previewPad=true;
    ps5::demo::runFrames(draw,frames?static_cast<unsigned>(std::strtoul(frames,nullptr,10)):2*previewHz,previewStep,
                         std::getenv("OPENNOW_PREVIEW_OUT"),"build/preview.ppm",frames!=nullptr);
    return 0;
#else
    storageError=opennow::appStorage::initialize();
    if(!storageError)storageError=initializeProfiles();
    opennow::gpu::initialize();
#ifdef OPENNOW_PS4
    if(FILE* f=std::fopen(opennow_storage_file("ui-perf.on"),"rb")){std::fclose(f);perfLogWanted=true;ps5::demo::setPerfLog(true);}
    // Video statistics and GPU drawing are on unless a marker turned them off; ps5::demo::run starts
    // the GPU presenter (or not) from these.
    if(FILE* f=std::fopen(opennow_storage_file("video-stats.off"),"rb")){std::fclose(f);videoStatsWanted=false;}
    opennow::ps4gpu::setStatistics(videoStatsWanted);
    gpuDrawWanted=opennow::ps4gpu::wanted();
    loadEndShortcut();
    // SCE_SYSTEM_SERVICE_PARAM_ID_ENTER_BUTTON_ASSIGN: 0 Circle confirms (Japan/Asia), 1 Cross.
    int enterButton=1;
    circleConfirms=sceSystemServiceParamGetInt(1000,&enterButton)==0&&enterButton==0;
    opennow::ui::setCircleConfirm(circleConfirms);
#endif
#ifdef OPENNOW_PS4
    // The PS4 loads libSceNet for a homebrew title only on request: calling sceNetInit without it
    // ended v00.01 at once (0xa0020101 PRX_NOT_RESOLVED_FUNCTION). The kit's resolver uses the same id.
    const bool netModule=sceSysmoduleLoadModuleInternal(0x8000001C)>=0;
    if (!netModule) {
        published.state=State::failed;
        std::snprintf(published.message,sizeof(published.message),"Could not load the network module. Close PBOX-NOW and start it again");
    }
    if (netModule) sceNetInit();
#else
    sceNetInit();
#endif
    sceUserServiceInitialize(nullptr); scePadInit();
    activeHttp=new opennow::Http;
    static opennow::art::Cache cache(opennow::art::httpsFetch,nullptr,storageError?nullptr:OPENNOW_ARTWORK_CACHE_PATH);
    {
        opennow::settingsFile::Saved saved;
        char startupSettings[384]{};
        // initializeProfiles() has already applied last-selection, so start in the language and
        // artwork mode of the highlighted profile rather than the first manifest entry.
        if(profileCount)std::snprintf(startupSettings,sizeof(startupSettings),"%s/profiles/%s/settings.bin",opennow_storage_root(),profileCards[profileSelected].id);
        const auto status=profileCount?opennow::settingsFile::load(startupSettings,saved):opennow::settingsFile::Status::unreadable;
        // Missing/corrupt/legacy settings deliberately fall back to English on the
        // first screen. Arabic is restored only from a valid v6 language record.
        languageArabic=false;
        if(status==opennow::settingsFile::Status::loaded) {
            artworkWanted=saved.artworkCache;
            languageArabic=saved.language==opennow::settingsFile::Language::arabic;
        }
        cache.setDiskEnabled(artworkWanted);
    }
    void* thread=nullptr;
    void* artThread=nullptr;
    void* attributes=nullptr;
#ifdef OPENNOW_PS4
    // Without libSceNet the worker's first request (and a cover art download) would crash the app: start
    // neither, so the message above stays up. Circle still closes the app (draw(), workerStarted).
    int threadResult=netModule?scePthreadAttrInit(&attributes):-1;
#else
    int threadResult=scePthreadAttrInit(&attributes);
#endif
    if(threadResult==0) {
        // TLS and session negotiation have nested bounded buffers.
        threadResult=scePthreadAttrSetstacksize(&attributes,2*1024*1024);
        if(threadResult==0) threadResult=scePthreadCreate(&thread,&attributes,worker,nullptr,"opennow-auth");
        scePthreadAttrDestroy(&attributes);
    }
#ifdef OPENNOW_PS4
    workerStarted=threadResult==0;
    if (threadResult!=0&&netModule) {
#else
    if (threadResult!=0) {
#endif
        published.state=State::failed;
        std::snprintf(published.message,sizeof(published.message),"Could not start networking worker");
    }
    int artResult=-1;
#ifdef OPENNOW_PS4
    if(netModule&&cache.ready()&&activeHttp->ready()&&scePthreadAttrInit(&attributes)==0) {
#else
    if(cache.ready()&&activeHttp->ready()&&scePthreadAttrInit(&attributes)==0) {
#endif
        artResult=scePthreadAttrSetstacksize(&attributes,1024*1024);
        if(artResult==0)artResult=scePthreadCreate(&artThread,&attributes,&opennow::art::Cache::run,&cache,"opennow-art");
        scePthreadAttrDestroy(&attributes);
    }
    if(artResult==0)artCache=&cache;
#ifdef OPENNOW_PS4
    // The screen thread reads the controller once per frame: keep it ahead of video work.
    scePthreadSetprio(scePthreadSelf(),470);
#endif
    ps5::demo::run(draw,"PBOX-NOW | By PBOX-NOW");
    cache.requestStop();
    tileCancel.store(true);
    if(tileThread)(void)scePthreadJoin(tileThread,nullptr);
    if(artResult==0)(void)scePthreadJoin(artThread,nullptr);
    if(threadResult==0)(void)scePthreadJoin(thread,nullptr);
    artCache=nullptr;
    opennow::gpu::shutdown();
    if(pad>=0){const PS5_PadVibration stopped{};(void)scePadSetVibration(pad,&stopped);(void)scePadClose(pad);}
    delete activeHttp;activeHttp=nullptr;
    (void)sceSystemServiceLoadExec("exit",nullptr);
    // Do not return through the native C runtime if the system rejects exit.
    for(;;)sceKernelUsleep(1000000);
#endif
}
