#include "ui_sdl_input.h"

#include <string.h>

static SDL_JoystickID controller_id(SDL_GameController *controller)
{
    return controller ? SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(controller)) : -1;
}

static void submit_motion(vui_sdl_input_t *input, SDL_SensorType type, const float data[3], SDL_bool device)
{
    float rotated[3] = {data[0], data[1], data[2]};

    // SDL's mobile sensors stay fixed to the device regardless of rotation.
    // Rotate here so they are what the user would expect.
    if (device) {
        switch (input->orientation) {
        case SDL_ORIENTATION_LANDSCAPE:
            rotated[0] = -data[1];
            rotated[1] = data[0];
            break;
        case SDL_ORIENTATION_LANDSCAPE_FLIPPED:
            rotated[0] = data[1];
            rotated[1] = -data[0];
            break;
        case SDL_ORIENTATION_PORTRAIT_FLIPPED:
            rotated[0] = -data[0];
            rotated[1] = -data[1];
            break;
        default:
            break;
        }
    }

    input->motion_handler(type, rotated);
}

static void close_controllers(vui_sdl_input_t *input)
{
    const float zero[3] = {0};
    if (input->accel_source == VUI_SDL_MOTION_CONTROLLER) {
        input->accel_source = VUI_SDL_MOTION_NONE;
        input->motion_handler(SDL_SENSOR_ACCEL, zero);
    }
    if (input->gyro_source == VUI_SDL_MOTION_CONTROLLER) {
        input->gyro_source = VUI_SDL_MOTION_NONE;
        input->motion_handler(SDL_SENSOR_GYRO, zero);
    }

    if (input->motion_controller && input->motion_controller != input->controller) {
        SDL_GameControllerClose(input->motion_controller);
    }
    if (input->controller) {
        SDL_GameControllerClose(input->controller);
    }
    input->controller = NULL;
    input->motion_controller = NULL;
}

static void close_device_sensors(vui_sdl_input_t *input)
{
    const float zero[3] = {0};
    if (input->accel_source == VUI_SDL_MOTION_DEVICE) {
        input->accel_source = VUI_SDL_MOTION_NONE;
        input->motion_handler(SDL_SENSOR_ACCEL, zero);
    }
    if (input->gyro_source == VUI_SDL_MOTION_DEVICE) {
        input->gyro_source = VUI_SDL_MOTION_NONE;
        input->motion_handler(SDL_SENSOR_GYRO, zero);
    }
    if (input->accel) {
        SDL_SensorClose(input->accel);
        input->accel = NULL;
    }
    if (input->gyro) {
        SDL_SensorClose(input->gyro);
        input->gyro = NULL;
    }
}

static SDL_bool enable_controller_sensor(SDL_GameController *controller, SDL_SensorType type)
{
    if (!controller || !SDL_GameControllerHasSensor(controller, type)) {
        return SDL_FALSE;
    }
    if (SDL_GameControllerSetSensorEnabled(controller, type, SDL_TRUE) == 0) {
        return SDL_TRUE;
    }
    SDL_Log("Failed to enable controller sensor %d: %s", type, SDL_GetError());
    return SDL_FALSE;
}

static void open_device_sensors(vui_sdl_input_t *input);

static void select_motion(vui_sdl_input_t *input)
{
    // Pick gyro sensor first, take acceleration from that. Fallback to built-in
    // phone sensor if controller has none.
    if (enable_controller_sensor(input->motion_controller, SDL_SENSOR_GYRO)) {
        close_device_sensors(input);
        input->gyro_source = VUI_SDL_MOTION_CONTROLLER;
        if (enable_controller_sensor(input->motion_controller, SDL_SENSOR_ACCEL)) {
            input->accel_source = VUI_SDL_MOTION_CONTROLLER;
        }
        return;
    }

    if (input->device_motion) {
        open_device_sensors(input);
        if (input->gyro) {
            input->gyro_source = VUI_SDL_MOTION_DEVICE;
            if (input->accel) {
                input->accel_source = VUI_SDL_MOTION_DEVICE;
            }
            return;
        }
    }

    // Still allow tilt/shake input when neither device has a working gyro.
    if (enable_controller_sensor(input->motion_controller, SDL_SENSOR_ACCEL)) {
        close_device_sensors(input);
        input->accel_source = VUI_SDL_MOTION_CONTROLLER;
    } else if (input->accel) {
        input->accel_source = VUI_SDL_MOTION_DEVICE;
    }
}

static void find_controller(vui_sdl_input_t *input)
{
    SDL_GameController *regular = NULL;
    SDL_GameController *steam = NULL;

    close_controllers(input);
    SDL_Log("Looking for game controllers...");
    for (int i = 0; i < SDL_NumJoysticks(); ++i) {
        // In particular, the legacy iOS accelerometer is not a controller
        if (!SDL_IsGameController(i)) {
            continue;
        }

        char guid[33];
        SDL_JoystickGetGUIDString(SDL_JoystickGetDeviceGUID(i), guid, sizeof(guid));

        // Ignore individual joycons in favor of combined joycond device
        if (!strcmp(guid, "0600c2f47e0500000620000000000000") || !strcmp(guid, "060091737e0500000720000000000000")) {
            continue;
        }

        const char *name = SDL_GameControllerNameForIndex(i);
        SDL_GameController **candidate = name && !strcmp(name, "Steam Virtual Gamepad") ? &steam : &regular;
        if (!*candidate) {
            *candidate = SDL_GameControllerOpen(i);
            if (!*candidate) {
                SDL_Log("Failed to open game controller %d: %s", i, SDL_GetError());
            }
        }
    }

    input->controller = steam ? steam : regular;
    input->motion_controller = regular ? regular : input->controller;
    select_motion(input);

    if (input->controller) {
        SDL_Log("Using game controller \"%s\"", SDL_GameControllerName(input->controller));
    }
    if (input->motion_controller &&
        (input->accel_source == VUI_SDL_MOTION_CONTROLLER ||
         input->gyro_source == VUI_SDL_MOTION_CONTROLLER)) {
        SDL_Log("Using \"%s\" for controller motion", SDL_GameControllerName(input->motion_controller));
    }
}

static void open_device_sensors(vui_sdl_input_t *input)
{
    if (!input->sensors_initialized) {
        if (SDL_InitSubSystem(SDL_INIT_SENSOR) < 0) {
            SDL_Log("Device motion unavailable: %s", SDL_GetError());
            return;
        }
        input->sensors_initialized = SDL_TRUE;
    }

    for (int i = 0; i < SDL_NumSensors(); ++i) {
        SDL_SensorType type = SDL_SensorGetDeviceType(i);
        SDL_Sensor **sensor;
        if (type == SDL_SENSOR_ACCEL) {
            sensor = &input->accel;
        } else if (type == SDL_SENSOR_GYRO) {
            sensor = &input->gyro;
        } else {
            continue;
        }
        if (!*sensor) {
            *sensor = SDL_SensorOpen(i);
            if (*sensor) {
                SDL_Log("Using device sensor \"%s\"", SDL_SensorGetName(*sensor));
            } else {
                SDL_Log("Failed to open device sensor %d: %s", i, SDL_GetError());
            }
        }
    }
}

void vui_sdl_input_init(vui_sdl_input_t *input, SDL_bool device_motion,
                        vui_sdl_motion_handler_t motion_handler)
{
    memset(input, 0, sizeof(*input));
    input->motion_handler = motion_handler;
    input->device_motion = device_motion;
    input->orientation = SDL_GetDisplayOrientation(0);
    find_controller(input);
}

void vui_sdl_input_handle_event(vui_sdl_input_t *input, const SDL_Event *event)
{
    switch (event->type) {
    case SDL_CONTROLLERDEVICEADDED: {
        const char *name = SDL_GameControllerNameForIndex(event->cdevice.which);
        SDL_bool using_steam = input->controller &&
            !strcmp(SDL_GameControllerName(input->controller), "Steam Virtual Gamepad");
        if (!input->controller ||
            (using_steam && input->motion_controller == input->controller) ||
            (!using_steam && name && !strcmp(name, "Steam Virtual Gamepad"))) {
            find_controller(input);
        }
        break;
    }
    case SDL_CONTROLLERDEVICEREMOVED:
        if (event->cdevice.which == controller_id(input->controller) ||
            event->cdevice.which == controller_id(input->motion_controller)) {
            find_controller(input);
        }
        break;
    case SDL_CONTROLLERSENSORUPDATE:
        if (event->csensor.which == controller_id(input->motion_controller) &&
            ((event->csensor.sensor == SDL_SENSOR_ACCEL && input->accel_source == VUI_SDL_MOTION_CONTROLLER) ||
             (event->csensor.sensor == SDL_SENSOR_GYRO && input->gyro_source == VUI_SDL_MOTION_CONTROLLER))) {
            submit_motion(input, event->csensor.sensor, event->csensor.data, SDL_FALSE);
        }
        break;
    case SDL_SENSORUPDATE:
        if (input->accel_source == VUI_SDL_MOTION_DEVICE && input->accel && event->sensor.which == SDL_SensorGetInstanceID(input->accel)) {
            submit_motion(input, SDL_SENSOR_ACCEL, event->sensor.data, SDL_TRUE);
        } else if (input->gyro_source == VUI_SDL_MOTION_DEVICE && input->gyro && event->sensor.which == SDL_SensorGetInstanceID(input->gyro)) {
            submit_motion(input, SDL_SENSOR_GYRO, event->sensor.data, SDL_TRUE);
        }
        break;
    case SDL_DISPLAYEVENT:
        if (event->display.display == 0 && event->display.event == SDL_DISPLAYEVENT_ORIENTATION && event->display.data1 != SDL_ORIENTATION_UNKNOWN) {
            input->orientation = (SDL_DisplayOrientation)event->display.data1;
            // A stationary sensor may not emit another event after rotation.
            // Immediately transform its latest reading into the new frame.
            float data[3];
            if (input->accel && SDL_SensorGetData(input->accel, data, 3) == 0) {
                submit_motion(input, SDL_SENSOR_ACCEL, data, SDL_TRUE);
            }
            if (input->gyro && SDL_SensorGetData(input->gyro, data, 3) == 0) {
                submit_motion(input, SDL_SENSOR_GYRO, data, SDL_TRUE);
            }
        }
        break;
    }
}

void vui_sdl_input_close(vui_sdl_input_t *input)
{
    close_controllers(input);
    close_device_sensors(input);
    if (input->sensors_initialized) {
        SDL_QuitSubSystem(SDL_INIT_SENSOR);
    }
    memset(input, 0, sizeof(*input));
}
