#include "crc16.h"
#include "proto.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_crc16_standard_vector(void)
{
    /* Standard CRC-16/CCITT-FALSE check value for "123456789" is 0x29B1 */
    const uint8_t vec[] = "123456789";
    uint16_t crc = crc16_ccitt(vec, 9U);
    assert(crc == 0x29B1U);
}

static void test_encode_decode_empty_payload(void)
{
    uint8_t buf[PROTO_MAX_FRAME_SIZE];
    size_t n = proto_encode(PROTO_CMD_GET_UPTIME, NULL, 0U, buf, sizeof(buf));
    assert(n == 6U);
    assert(buf[0] == PROTO_SOF0);
    assert(buf[1] == PROTO_SOF1);
    assert(buf[2] == PROTO_CMD_GET_UPTIME);
    assert(buf[3] == 0U);

    proto_parser_t parser;
    proto_frame_t frame;
    proto_parser_init(&parser);

    proto_parse_result_t res = PROTO_PARSE_IN_PROGRESS;
    for (size_t i = 0; i < n; ++i) {
        res = proto_parser_feed(&parser, buf[i], &frame);
        if (i + 1U < n) {
            assert(res == PROTO_PARSE_IN_PROGRESS);
        }
    }
    assert(res == PROTO_PARSE_FRAME_READY);
    assert(frame.cmd == PROTO_CMD_GET_UPTIME);
    assert(frame.len == 0U);
}

static void test_encode_decode_with_noise_and_repeated_sof0(void)
{
    uint8_t payload[5];
    payload[0] = PROTO_CMD_GET_UPTIME;
    proto_put_u32_le(&payload[1], 0x12345678U);

    uint8_t buf[PROTO_MAX_FRAME_SIZE];
    size_t n = proto_encode(PROTO_CMD_ACK, payload, sizeof(payload), buf, sizeof(buf));
    assert(n == 11U);

    proto_parser_t parser;
    proto_frame_t frame;
    proto_parser_init(&parser);

    /* Feed leading garbage including 0xAA 0xAA before valid 0xAA 0x55 */
    const uint8_t noise[] = {0x00U, 0xFFU, 0xAAU, 0x01U, 0xAAU, 0xAAU};
    for (size_t i = 0; i < sizeof(noise); ++i) {
        assert(proto_parser_feed(&parser, noise[i], &frame) == PROTO_PARSE_IN_PROGRESS);
    }

    proto_parse_result_t res = PROTO_PARSE_IN_PROGRESS;
    for (size_t i = 0; i < n; ++i) {
        res = proto_parser_feed(&parser, buf[i], &frame);
    }
    assert(res == PROTO_PARSE_FRAME_READY);
    assert(frame.cmd == PROTO_CMD_ACK);
    assert(frame.len == 5U);
    assert(frame.payload[0] == PROTO_CMD_GET_UPTIME);
    assert(proto_get_u32_le(&frame.payload[1]) == 0x12345678U);
}

static void test_crc_mismatch_and_recovery(void)
{
    uint8_t payload[] = {PROTO_LED_TOGGLE};
    uint8_t buf[PROTO_MAX_FRAME_SIZE];
    size_t n = proto_encode(PROTO_CMD_SET_LED, payload, 1U, buf, sizeof(buf));
    assert(n == 7U);

    /* Corrupt last byte (CRC low) */
    buf[n - 1U] ^= 0x01U;

    proto_parser_t parser;
    proto_frame_t frame;
    proto_parser_init(&parser);

    proto_parse_result_t res = PROTO_PARSE_IN_PROGRESS;
    for (size_t i = 0; i < n; ++i) {
        res = proto_parser_feed(&parser, buf[i], &frame);
    }
    assert(res == PROTO_PARSE_ERR_CRC);

    /* Next valid frame should parse cleanly */
    buf[n - 1U] ^= 0x01U;
    for (size_t i = 0; i < n; ++i) {
        res = proto_parser_feed(&parser, buf[i], &frame);
    }
    assert(res == PROTO_PARSE_FRAME_READY);
    assert(frame.cmd == PROTO_CMD_SET_LED);
    assert(frame.len == 1U);
    assert(frame.payload[0] == PROTO_LED_TOGGLE);
}

static void test_len_overflow_rejected(void)
{
    proto_parser_t parser;
    proto_parser_init(&parser);

    assert(proto_parser_feed(&parser, PROTO_SOF0, NULL) == PROTO_PARSE_IN_PROGRESS);
    assert(proto_parser_feed(&parser, PROTO_SOF1, NULL) == PROTO_PARSE_IN_PROGRESS);
    assert(proto_parser_feed(&parser, PROTO_CMD_PING, NULL) == PROTO_PARSE_IN_PROGRESS);
    assert(proto_parser_feed(&parser, PROTO_MAX_PAYLOAD + 1U, NULL) == PROTO_PARSE_ERR_LEN);

    /* Buffer capacity checks in encoder */
    uint8_t small_buf[4];
    assert(proto_encode(PROTO_CMD_PING, NULL, 0U, small_buf, sizeof(small_buf)) == 0U);
    assert(proto_encode(PROTO_CMD_PING, small_buf, PROTO_MAX_PAYLOAD + 1U, small_buf, sizeof(small_buf)) == 0U);
}

static void test_telemetry_and_actuators_frames(void)
{
    uint8_t telem[PROTO_TELEMETRY_ACK_LEN];
    telem[0] = PROTO_CMD_GET_TELEMETRY;
    proto_put_u32_le(&telem[1], 42000U);
    proto_put_u16_le(&telem[5], 345U);
    telem[7] = 1U;
    telem[8] = 0U;
    telem[9] = 4U;
    telem[10] = 0xDEU;
    telem[11] = 0xADU;
    telem[12] = 0xBEU;
    telem[13] = 0xEFU;
    telem[14] = (uint8_t)(PROTO_ACT_RELAY | PROTO_ACT_RGB_G);

    uint8_t buf[PROTO_MAX_FRAME_SIZE];
    size_t n = proto_encode(PROTO_CMD_ACK, telem, sizeof(telem), buf, sizeof(buf));
    assert(n == PROTO_HEADER_SIZE + PROTO_TELEMETRY_ACK_LEN + PROTO_CRC_SIZE);

    proto_parser_t parser;
    proto_frame_t frame;
    proto_parser_init(&parser);
    proto_parse_result_t res = PROTO_PARSE_IN_PROGRESS;
    for (size_t i = 0; i < n; ++i) {
        res = proto_parser_feed(&parser, buf[i], &frame);
    }
    assert(res == PROTO_PARSE_FRAME_READY);
    assert(frame.cmd == PROTO_CMD_ACK);
    assert(frame.len == PROTO_TELEMETRY_ACK_LEN);
    assert(frame.payload[0] == PROTO_CMD_GET_TELEMETRY);
    assert(proto_get_u32_le(&frame.payload[1]) == 42000U);
    assert(proto_get_u16_le(&frame.payload[5]) == 345U);
    assert(frame.payload[7] == 1U);
    assert(frame.payload[9] == 4U);
    assert(frame.payload[10] == 0xDEU && frame.payload[13] == 0xEFU);
    assert(frame.payload[14] == (uint8_t)(PROTO_ACT_RELAY | PROTO_ACT_RGB_G));

    uint8_t act_req[1] = { (uint8_t)(PROTO_ACT_RGB_R | PROTO_ACT_BUZZER) };
    n = proto_encode(PROTO_CMD_SET_ACTUATORS, act_req, sizeof(act_req), buf, sizeof(buf));
    assert(n == 7U);
    for (size_t i = 0; i < n; ++i) {
        res = proto_parser_feed(&parser, buf[i], &frame);
    }
    assert(res == PROTO_PARSE_FRAME_READY);
    assert(frame.cmd == PROTO_CMD_SET_ACTUATORS);
    assert(frame.len == 1U);
    assert(frame.payload[0] == (uint8_t)(PROTO_ACT_RGB_R | PROTO_ACT_BUZZER));
}

int main(void)
{
    test_crc16_standard_vector();
    test_encode_decode_empty_payload();
    test_encode_decode_with_noise_and_repeated_sof0();
    test_crc_mismatch_and_recovery();
    test_len_overflow_rejected();
    test_telemetry_and_actuators_frames();
    printf("All common protocol unit tests passed!\n");
    return 0;
}
