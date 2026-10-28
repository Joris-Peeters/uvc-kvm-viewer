#include "ch9329_proto.h"

#include "test.h"

typedef struct {
    int count;
    ch9329_frame last;
    uint8_t data[CH9329_MAX_DATA];
} frames;

static void on_frame(const ch9329_frame *f, void *ctx) {
    frames *fr = ctx;
    fr->count++;
    fr->last = *f;
    memcpy(fr->data, f->data, f->len);
    fr->last.data = fr->data;
}

static void test_encode(void) {
    uint8_t buf[CH9329_MAX_FRAME];
    // GET_INFO from the datasheet: 57 AB 00 01 00 03
    size_t n = ch9329_encode(buf, 0, CH9329_CMD_GET_INFO, nullptr, 0);
    CHECK(n == 6);
    CHECK(memcmp(buf, (uint8_t[]){0x57, 0xAB, 0x00, 0x01, 0x00, 0x03}, 6) == 0);

    // Keyboard "a" pressed: 57 AB 00 02 08 00 00 04 00 00 00 00 00 10
    n = ch9329_encode_keyboard(buf, 0, 0, (uint8_t[6]){0x04});
    CHECK(n == 14);
    CHECK(buf[4] == 8 && buf[7] == 0x04 && buf[13] == 0x10);

    n = ch9329_encode_mouse_abs(buf, 0, CH9329_BUTTON_LEFT, 5000, -3, 300);
    CHECK(n == 13);
    CHECK(buf[5] == 0x02 && buf[6] == CH9329_BUTTON_LEFT);
    CHECK(buf[7] == 0xFF && buf[8] == 0x0F); // x clamped to 4095
    CHECK(buf[9] == 0 && buf[10] == 0);      // y clamped to 0
    CHECK(buf[11] == 127);

    n = ch9329_encode_mouse_rel(buf, 0, 0, -500, 20, -1);
    CHECK(n == 11);
    CHECK(buf[7] == (uint8_t)-127 && buf[8] == 20 && buf[9] == 0xFF);

    n = ch9329_encode_consumer(buf, 0, CH9329_CONSUMER_REWIND | CH9329_CONSUMER_VOLUME_UP);
    CHECK(n == 10);
    CHECK(buf[5] == 0x02 && buf[6] == 0x01 && buf[7] == 0x00 && buf[8] == 0x80);

    n = ch9329_encode_system(buf, 0, CH9329_SYSTEM_SLEEP);
    CHECK(n == 8 && buf[5] == 0x01 && buf[6] == CH9329_SYSTEM_SLEEP);
}

static void test_parser(void) {
    ch9329_parser p;
    ch9329_parser_reset(&p);
    frames fr = {0};

    // GET_INFO reply from hardware.md, preceded by garbage and a false start.
    uint8_t reply[] = {0x00, 0x57, 0x12, 0x57, 0x57, 0xAB, 0x00, 0x81, 0x08, 0x38,
                       0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    uint8_t sum = 0;
    for (size_t i = 4; i < sizeof reply - 1; i++)
        sum += reply[i];
    reply[sizeof reply - 1] = sum;
    ch9329_parser_feed(&p, reply, sizeof reply, on_frame, &fr);
    CHECK(fr.count == 1);
    CHECK(fr.last.cmd == 0x81 && fr.last.len == 8);

    ch9329_info info;
    CHECK(ch9329_decode_info(&fr.last, &info));
    CHECK(info.version == 0x38 && info.target_usb && info.leds == CH9329_LED_NUM);
    CHECK(ch9329_guess_variant(&info) == CH9329_VARIANT_WCH);

    // A corrupted checksum is dropped, the next frame still parses, even fed byte by byte.
    uint8_t bad[] = {0x57, 0xAB, 0x00, 0x82, 0x01, 0x00, 0x00};
    uint8_t good[] = {0x57, 0xAB, 0x00, 0x82, 0x01, 0x00, 0x85};
    ch9329_parser_feed(&p, bad, sizeof bad, on_frame, &fr);
    CHECK(fr.count == 1);
    for (size_t i = 0; i < sizeof good; i++)
        ch9329_parser_feed(&p, good + i, 1, on_frame, &fr);
    CHECK(fr.count == 2 && fr.last.cmd == 0x82 && fr.last.data[0] == CH9329_STATUS_OK);

    // CH32V208: board id 1, byte 3 = 6.
    ch9329_info v208 = {.version = 1, .raw = {1, 1, 0, 6}};
    CHECK(ch9329_guess_variant(&v208) == CH9329_VARIANT_CH32V208);
}

int main(void) {
    test_encode();
    test_parser();
    return test_result();
}
