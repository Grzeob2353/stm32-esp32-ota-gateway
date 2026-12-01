#include "proto.h"
#include "crc16.h"

#include <string.h>

void proto_parser_init(proto_parser_t *parser)
{
    if (!parser) {
        return;
    }
    parser->state = PROTO_STATE_WAIT_SOF0;
    parser->frame.cmd = 0U;
    parser->frame.len = 0U;
    parser->payload_idx = 0U;
    parser->rx_crc = 0U;
    parser->calc_crc = 0xFFFFU;
}

proto_parse_result_t proto_parser_feed(proto_parser_t *parser,
                                       uint8_t byte,
                                       proto_frame_t *out_frame)
{
    if (!parser) {
        return PROTO_PARSE_IN_PROGRESS;
    }

    switch (parser->state) {
    case PROTO_STATE_WAIT_SOF0:
        if (byte == PROTO_SOF0) {
            parser->state = PROTO_STATE_WAIT_SOF1;
        }
        return PROTO_PARSE_IN_PROGRESS;

    case PROTO_STATE_WAIT_SOF1:
        if (byte == PROTO_SOF1) {
            parser->state = PROTO_STATE_WAIT_CMD;
            parser->calc_crc = 0xFFFFU;
            parser->payload_idx = 0U;
        } else if (byte == PROTO_SOF0) {
            /* Stay in WAIT_SOF1 for sequences like 0xAA 0xAA 0x55 */
            parser->state = PROTO_STATE_WAIT_SOF1;
        } else {
            parser->state = PROTO_STATE_WAIT_SOF0;
        }
        return PROTO_PARSE_IN_PROGRESS;

    case PROTO_STATE_WAIT_CMD:
        parser->frame.cmd = byte;
        parser->calc_crc = crc16_ccitt_update(parser->calc_crc, &byte, 1U);
        parser->state = PROTO_STATE_WAIT_LEN;
        return PROTO_PARSE_IN_PROGRESS;

    case PROTO_STATE_WAIT_LEN:
        if (byte > PROTO_MAX_PAYLOAD) {
            parser->state = PROTO_STATE_WAIT_SOF0;
            return PROTO_PARSE_ERR_LEN;
        }
        parser->frame.len = byte;
        parser->calc_crc = crc16_ccitt_update(parser->calc_crc, &byte, 1U);
        parser->payload_idx = 0U;
        if (byte == 0U) {
            parser->state = PROTO_STATE_WAIT_CRC_HI;
        } else {
            parser->state = PROTO_STATE_WAIT_PAYLOAD;
        }
        return PROTO_PARSE_IN_PROGRESS;

    case PROTO_STATE_WAIT_PAYLOAD:
        parser->frame.payload[parser->payload_idx++] = byte;
        parser->calc_crc = crc16_ccitt_update(parser->calc_crc, &byte, 1U);
        if (parser->payload_idx >= parser->frame.len) {
            parser->state = PROTO_STATE_WAIT_CRC_HI;
        }
        return PROTO_PARSE_IN_PROGRESS;

    case PROTO_STATE_WAIT_CRC_HI:
        parser->rx_crc = (uint16_t)((uint16_t)byte << 8);
        parser->state = PROTO_STATE_WAIT_CRC_LO;
        return PROTO_PARSE_IN_PROGRESS;

    case PROTO_STATE_WAIT_CRC_LO:
        parser->rx_crc |= (uint16_t)byte;
        parser->state = PROTO_STATE_WAIT_SOF0;
        if (parser->rx_crc != parser->calc_crc) {
            return PROTO_PARSE_ERR_CRC;
        }
        if (out_frame) {
            out_frame->cmd = parser->frame.cmd;
            out_frame->len = parser->frame.len;
            if (parser->frame.len > 0U) {
                memcpy(out_frame->payload, parser->frame.payload, parser->frame.len);
            }
        }
        return PROTO_PARSE_FRAME_READY;
    }

    parser->state = PROTO_STATE_WAIT_SOF0;
    return PROTO_PARSE_IN_PROGRESS;
}

size_t proto_encode(uint8_t cmd,
                    const uint8_t *payload,
                    uint8_t len,
                    uint8_t *out_buf,
                    size_t out_cap)
{
    if (!out_buf || len > PROTO_MAX_PAYLOAD) {
        return 0U;
    }
    if (len > 0U && !payload) {
        return 0U;
    }

    const size_t total_len = PROTO_HEADER_SIZE + (size_t)len + PROTO_CRC_SIZE;
    if (out_cap < total_len) {
        return 0U;
    }

    out_buf[0] = PROTO_SOF0;
    out_buf[1] = PROTO_SOF1;
    out_buf[2] = cmd;
    out_buf[3] = len;

    if (len > 0U) {
        memcpy(&out_buf[4], payload, len);
    }

    const uint16_t crc = crc16_ccitt(&out_buf[2], 2U + (size_t)len);
    out_buf[4U + len] = (uint8_t)((crc >> 8) & 0xFFU);
    out_buf[5U + len] = (uint8_t)(crc & 0xFFU);

    return total_len;
}
