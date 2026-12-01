#ifndef GATEWAY_PROTO_H
#define GATEWAY_PROTO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Wire format:
 *   [SOF0: 0xAA][SOF1: 0x55][CMD: 1B][LEN: 1B][PAYLOAD: 0..240B][CRC_HI: 1B][CRC_LO: 1B]
 * CRC16-CCITT (poly 0x1021, init 0xFFFF) covers [CMD, LEN, PAYLOAD...].
 */
#define PROTO_SOF0            0xAAU
#define PROTO_SOF1            0x55U
#define PROTO_HEADER_SIZE     4U /* SOF0 + SOF1 + CMD + LEN */
#define PROTO_CRC_SIZE        2U
#define PROTO_MAX_PAYLOAD     240U
#define PROTO_MAX_FRAME_SIZE  (PROTO_HEADER_SIZE + PROTO_MAX_PAYLOAD + PROTO_CRC_SIZE)

typedef enum {
    PROTO_CMD_ACK              = 0x01U, /* Payload: [acked_cmd, optional data...] */
    PROTO_CMD_NACK             = 0x02U, /* Payload: [nacked_cmd, proto_err_t]     */
    PROTO_CMD_PING             = 0x10U, /* Req: empty; Resp ACK: [0x10]           */
    PROTO_CMD_GET_UPTIME       = 0x11U, /* Req: empty; Resp ACK: [0x11, u32_le]   */
    PROTO_CMD_SET_LED          = 0x12U, /* Req: [proto_led_mode_t]; Resp ACK: [0x12, state] */
    PROTO_CMD_GET_VERSION      = 0x13U, /* Req: empty; Resp ACK: [0x13, maj, min, patch]    */
    PROTO_CMD_GET_TELEMETRY    = 0x14U, /* Req: empty; Resp ACK: [0x14, 14B telemetry]      */
    PROTO_CMD_SET_ACTUATORS    = 0x15U, /* Req: [mask]; Resp ACK: [0x15, applied_mask]      */
    PROTO_CMD_ENTER_BOOTLOADER = 0x20U  /* Jump to ROM bootloader for AN3155 OTA            */
} proto_cmd_t;

/* Actuator bitmask for PROTO_CMD_SET_ACTUATORS / telemetry actuators_mask */
#define PROTO_ACT_RELAY  (1U << 0)
#define PROTO_ACT_RGB_R  (1U << 1)
#define PROTO_ACT_RGB_G  (1U << 2)
#define PROTO_ACT_RGB_B  (1U << 3)
#define PROTO_ACT_BUZZER (1U << 4)
#define PROTO_ACT_PC13   (1U << 5) /* Read-only status bit in telemetry */

#define PROTO_TELEMETRY_ACK_LEN 15U

typedef enum {
    PROTO_LED_OFF    = 0x00U,
    PROTO_LED_ON     = 0x01U,
    PROTO_LED_TOGGLE = 0x02U
} proto_led_mode_t;

typedef enum {
    PROTO_ERR_OK          = 0x00U,
    PROTO_ERR_BAD_CRC     = 0x01U,
    PROTO_ERR_BAD_LEN     = 0x02U,
    PROTO_ERR_UNKNOWN_CMD = 0x03U,
    PROTO_ERR_BAD_ARG     = 0x04U
} proto_err_t;

typedef enum {
    PROTO_PARSE_IN_PROGRESS = 0,
    PROTO_PARSE_FRAME_READY = 1,
    PROTO_PARSE_ERR_CRC     = -1,
    PROTO_PARSE_ERR_LEN     = -2
} proto_parse_result_t;

typedef struct {
    uint8_t cmd;
    uint8_t len;
    uint8_t payload[PROTO_MAX_PAYLOAD];
} proto_frame_t;

typedef enum {
    PROTO_STATE_WAIT_SOF0 = 0,
    PROTO_STATE_WAIT_SOF1,
    PROTO_STATE_WAIT_CMD,
    PROTO_STATE_WAIT_LEN,
    PROTO_STATE_WAIT_PAYLOAD,
    PROTO_STATE_WAIT_CRC_HI,
    PROTO_STATE_WAIT_CRC_LO
} proto_parser_state_t;

typedef struct {
    proto_parser_state_t state;
    proto_frame_t        frame;
    uint8_t              payload_idx;
    uint16_t             rx_crc;
    uint16_t             calc_crc;
} proto_parser_t;

void proto_parser_init(proto_parser_t *parser);

/**
 * Feed one byte into the streaming frame parser.
 * When PROTO_PARSE_FRAME_READY is returned, out_frame (if non-NULL) receives
 * the decoded frame and the parser automatically resets for the next frame.
 */
proto_parse_result_t proto_parser_feed(proto_parser_t *parser,
                                       uint8_t byte,
                                       proto_frame_t *out_frame);

/**
 * Encode a frame into out_buf.
 * Returns total encoded length in bytes, or 0 on error (buffer too small or payload too large).
 */
size_t proto_encode(uint8_t cmd,
                    const uint8_t *payload,
                    uint8_t len,
                    uint8_t *out_buf,
                    size_t out_cap);

/* Little-endian helpers for multi-byte payload fields */
static inline void proto_put_u16_le(uint8_t *dst, uint16_t val)
{
    dst[0] = (uint8_t)(val & 0xFFU);
    dst[1] = (uint8_t)((val >> 8) & 0xFFU);
}

static inline uint16_t proto_get_u16_le(const uint8_t *src)
{
    return (uint16_t)(((uint16_t)src[0]) | ((uint16_t)src[1] << 8));
}

static inline void proto_put_u32_le(uint8_t *dst, uint32_t val)
{
    dst[0] = (uint8_t)(val & 0xFFU);
    dst[1] = (uint8_t)((val >> 8) & 0xFFU);
    dst[2] = (uint8_t)((val >> 16) & 0xFFU);
    dst[3] = (uint8_t)((val >> 24) & 0xFFU);
}

static inline uint32_t proto_get_u32_le(const uint8_t *src)
{
    return ((uint32_t)src[0]) |
           ((uint32_t)src[1] << 8) |
           ((uint32_t)src[2] << 16) |
           ((uint32_t)src[3] << 24);
}

#ifdef __cplusplus
}
#endif

#endif /* GATEWAY_PROTO_H */
