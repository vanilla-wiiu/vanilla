#ifndef VANILLA_PIPE_PROTOCOL_H
#define VANILLA_PIPE_PROTOCOL_H

#include <assert.h>
#include <stddef.h>

#include <vanilla.h>

#define VANILLA_PIPE_CMD_SERVER_PORT 51000
#define VANILLA_PIPE_CMD_CLIENT_PORT 51100

static const uint16_t PORT_MSG = 50110;
static const uint16_t PORT_VID = 50120;
static const uint16_t PORT_AUD = 50121;
static const uint16_t PORT_HID = 50122;
static const uint16_t PORT_CMD = 50123;

#define VANILLA_PIPE_CC_SYNC             0x80
#define VANILLA_PIPE_CC_CONNECT          0x81
#define VANILLA_PIPE_CC_BIND_ACK         0x82
#define VANILLA_PIPE_CC_STATUS           0x83
#define VANILLA_PIPE_CC_PING             0x84
#define VANILLA_PIPE_CC_BUSY             0x85
#define VANILLA_PIPE_CC_UNBIND           0x86
#define VANILLA_PIPE_CC_SYNC_SUCCESS     0x87
#define VANILLA_PIPE_CC_CONNECTED        0x88
#define VANILLA_PIPE_CC_DISCONNECTED     0x89
#define VANILLA_PIPE_CC_INSTALL_POLKIT   0x8A
#define VANILLA_PIPE_CC_UNINSTALL_POLKIT 0x8B
#define VANILLA_PIPE_CC_QUIT             0x90

#pragma pack(push, 1)
typedef struct {
    uint16_t code;
    uint8_t region;
} vanilla_pipe_sync_info_t;

typedef struct {
    int32_t status;
} vanilla_pipe_status_info_t;

typedef struct {
    uint8_t control_code;

    union {
        vanilla_pipe_sync_info_t sync;
        vanilla_connection_t connection;
        vanilla_pipe_status_info_t status;
    };
} vanilla_pipe_command_t;

#pragma pack(pop)

static_assert(sizeof(vanilla_connection_t) == 39, "Incorrect connection size");
static_assert(offsetof(vanilla_connection_t, region) == 38, "Incorrect connection region offset");
static_assert(sizeof(vanilla_pipe_command_t) == 40, "Incorrect command size");
static_assert(offsetof(vanilla_pipe_command_t, sync) == 1, "Incorrect payload offset");
static_assert(sizeof(vanilla_pipe_sync_info_t) == 3, "Incorrect sync size");
static_assert(offsetof(vanilla_pipe_sync_info_t, region) == 2, "Incorrect sync region offset");
static_assert(sizeof(vanilla_pipe_status_info_t) == 4, "Incorrect status size");

#endif // VANILLA_PIPE_PROTOCOL_H
