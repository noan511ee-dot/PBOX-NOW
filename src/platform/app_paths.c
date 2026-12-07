// SPDX-License-Identifier: GPL-3.0-or-later
#include <string.h>
#include <stdio.h>
#include "../app_storage.h"

enum { file_size = 320 };
static const char app_root[] = OPENNOW_SANDBOX_APP_ROOT;
static const char storage_root[] = OPENNOW_SANDBOX_STORAGE_ROOT;

#define APP_FILES(X) X("assets/cacert.pem") X("assets/forwarder-template") \
    X("assets/audio/interface.pboxopus") X("assets/audio/navigation.pcm") X("opennow-tile-installer.elf")
#define STORAGE_FILES(X) X("account.bin") X("settings.bin") X("session.bin") X("artwork") \
    X("network.log") X("media.log") X("ui-perf.log") X("ui-perf.on") X("end-shortcut.bin") X("recent.bin") X("favorites.bin") X("hwdec.try") X("video-sps.bin") X("live-video.status") X("tile-stage") X("gpu-present.off") X("video-stats.off")
#define NAME(n) n,
#define APP_PATH(n) OPENNOW_SANDBOX_APP_ROOT "/" n,
#define STORAGE_PATH(n) OPENNOW_SANDBOX_STORAGE_ROOT "/" n,
static const char *const app_names[] = {APP_FILES(NAME)};
static const char *const storage_names[] = {STORAGE_FILES(NAME)};
static const char app_files[][file_size] = {APP_FILES(APP_PATH)};
static const char storage_files[][file_size] = {STORAGE_FILES(STORAGE_PATH)};
enum {
    app_count = sizeof(app_names) / sizeof(app_names[0]),
    storage_count = sizeof(storage_names) / sizeof(storage_names[0])
};

const char *opennow_app_root(void) { return app_root; }
const char *opennow_storage_root(void) { return storage_root; }

static char active_profile[33];
static char profile_paths[storage_count][file_size];

void opennow_set_active_profile(const char *id)
{
    if (!id || strlen(id) != 32) { active_profile[0] = 0; return; }
    for (unsigned i = 0; i < 32; ++i)
        if (!((id[i] >= '0' && id[i] <= '9') || (id[i] >= 'a' && id[i] <= 'f'))) {
            active_profile[0] = 0; return;
        }
    memcpy(active_profile, id, 32); active_profile[32] = 0;
}

const char *opennow_app_file(const char *name)
{
    for (unsigned i = 0; i < app_count; ++i)
        if (!strcmp(app_names[i], name))
            return app_files[i];
    return "";
}

const char *opennow_storage_file(const char *name)
{
    for (unsigned i = 0; i < storage_count; ++i)
        if (!strcmp(storage_names[i], name)) {
            if (active_profile[0] && (!strcmp(name,"account.bin") || !strcmp(name,"settings.bin") ||
                !strcmp(name,"session.bin") || !strcmp(name,"recent.bin") || !strcmp(name,"favorites.bin"))) {
                if (snprintf(profile_paths[i], sizeof(profile_paths[i]), "%s/profiles/%s/%s", storage_root, active_profile, name) >= (int)sizeof(profile_paths[i])) return "";
                return profile_paths[i];
            }
            return storage_files[i];
        }
    return "";
}
