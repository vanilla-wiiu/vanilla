#include "menu.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include <vanilla.h>

#include "config.h"
#include "lang.h"
#include "menu_common.h"
#include "menu_game.h"
#include "menu_hud.h"
#include "menu_main.h"
#include "platform.h"
#include "ui/ui_util.h"

#if defined(__linux__) && !defined(ANDROID) && !defined(__ANDROID__)
#include <pthread.h>
#include <string.h>

#define VOLUME_HELPER "/usr/libexec/vanilla-volume"

static pthread_mutex_t volume_mutex = PTHREAD_MUTEX_INITIALIZER;
static int pending_volume = -1;

static void *run_volume_helper(void *unused)
{
    pthread_mutex_lock(&volume_mutex);

    int volume;
    do {
        volume = pending_volume;
        pthread_mutex_unlock(&volume_mutex);

        char command[sizeof(VOLUME_HELPER " 100")];
        snprintf(command, sizeof(command), VOLUME_HELPER " %d", volume);
        system(command);

        pthread_mutex_lock(&volume_mutex);
    } while (volume != pending_volume);

    pending_volume = -1;

    pthread_mutex_unlock(&volume_mutex);

    return NULL;
}

static int set_volume(int volume)
{
    if (access(VOLUME_HELPER, X_OK) != 0) {
        return 0;
    }

    pthread_mutex_lock(&volume_mutex);

    if (pending_volume == -1) {
        pthread_t thread;
        int error = pthread_create(&thread, NULL, run_volume_helper, NULL);
        if (error != 0) {
            pthread_mutex_unlock(&volume_mutex);
            vpilog("Failed to start volume helper thread: %s\n", strerror(error));
            return 0;
        }
        pthread_detach(thread);
    }

    pending_volume = volume;

    pthread_mutex_unlock(&volume_mutex);

    return 1;
}
#endif

void vpi_mic_callback(void *userdata, const uint8_t *data, size_t len)
{
	vanilla_send_audio(data, len);
}

void vpi_menu_init(vui_context_t *vui)
{
	// Set microphone callback
	vui_mic_callback_set(vui, vpi_mic_callback, 0);

#if defined(__linux__) && !defined(ANDROID) && !defined(__ANDROID__)
    set_volume(vpi_config.volume);
#endif

    if (vpi_config.autoconnect != -1) {
        vpi_menu_game(vui, (void *)(intptr_t) vpi_config.autoconnect);
    } else {
        // Start with main menu
        vpi_menu_main(vui, 0);
    }
}

void vpi_menu_action(vui_context_t *vui, vpi_extra_action_t action)
{
    switch (action) {
    case VPI_ACTION_SCREENSHOT:
    {
        if (vui_game_mode_get(vui)) {
            vpi_take_screenshot();
        }
        break;
    }
    case VPI_ACTION_TOGGLE_RECORDING:
    {
        vpi_toggle_recording();
        break;
    }
    case VPI_ACTION_ESCAPE:
    {
        if (vui_game_mode_get(vui)) {
            if (!vui_hud_is_enabled(vui)) {
                vui_hud_enable(vui, 1);
            } else {
                vpi_menu_hud_close(vui, NULL);
            }
        } else {
            // Quit Vanilla entirely
            vpi_menu_quit_vanilla(vui);
        }
        break;
    }
    case VPI_ACTION_TOGGLE_FULLSCREEN:
    {
        vpi_config.fullscreen = !vpi_config.fullscreen;
        vpi_config_save();
        vui_set_fullscreen(vui, vpi_config.fullscreen);
        break;
    }
    case VPI_ACTION_VOLUME_UP:
    case VPI_ACTION_VOLUME_DOWN:
    {
#if defined(__linux__) && !defined(ANDROID) && !defined(__ANDROID__)
        const int step = 5;
        int delta = action == VPI_ACTION_VOLUME_UP ? step : -step;
        int volume = CLAMP(vpi_config.volume + delta, 0, 100);
        if (set_volume(volume)) {
            vpi_config.volume = volume;
            vpi_config_save();

            char buf[100];
            sprintf(buf, lang(VPI_LANG_VOLUME), volume);
            vpi_show_toast(buf);
        }
#endif
        break;
    }
    }
}
