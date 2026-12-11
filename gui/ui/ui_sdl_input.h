#ifndef VANILLA_UI_SDL_INPUT_H
#define VANILLA_UI_SDL_INPUT_H

#include <SDL2/SDL.h>

typedef enum {
    VUI_SDL_MOTION_NONE,
    VUI_SDL_MOTION_CONTROLLER,
    VUI_SDL_MOTION_DEVICE,
} vui_sdl_motion_source_t;

typedef void (*vui_sdl_motion_handler_t)(SDL_SensorType type, const float data[3]);

typedef struct {
    SDL_GameController *controller;

    // May be the same as `controller`, or may be a separate device (e.g. Steam Deck physical hardware)
    SDL_GameController *motion_controller;

    SDL_Sensor *accel;
    SDL_Sensor *gyro;
    SDL_bool device_motion;
    SDL_bool sensors_initialized;
    vui_sdl_motion_source_t accel_source;
    vui_sdl_motion_source_t gyro_source;
    SDL_DisplayOrientation orientation;
    vui_sdl_motion_handler_t motion_handler;
} vui_sdl_input_t;

void vui_sdl_input_init(vui_sdl_input_t *input, SDL_bool device_motion, vui_sdl_motion_handler_t motion_handler);
void vui_sdl_input_handle_event(vui_sdl_input_t *input, const SDL_Event *event);
void vui_sdl_input_close(vui_sdl_input_t *input);

#endif
