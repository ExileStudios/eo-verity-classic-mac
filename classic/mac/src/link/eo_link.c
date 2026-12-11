/*
 * eo_link.c - SLIP framing and CRC for the Mac-to-bridge serial link. See eo_link.h.
 */
#include "eo_link.h"

unsigned int eo_crc16_update(unsigned int crc, const unsigned char *data, size_t length)
{
    size_t i;
    int bit;

    for (i = 0; i < length; i++) {
        crc ^= (unsigned int)data[i] << 8;
        for (bit = 0; bit < 8; bit++)
            crc = (crc & 0x8000) ? ((crc << 1) ^ 0x1021) & 0xFFFF : (crc << 1) & 0xFFFF;
    }
    return crc;
}

unsigned int eo_crc16(const unsigned char *data, size_t length)
{
    return eo_crc16_update(0xFFFF, data, length);
}

/* Appends one byte, escaped. */
static size_t eo_slip_put(unsigned char *out, size_t at, unsigned char byte)
{
    if (byte == EO_SLIP_END) {
        out[at++] = EO_SLIP_ESC;
        out[at++] = EO_SLIP_ESC_END;
    } else if (byte == EO_SLIP_ESC) {
        out[at++] = EO_SLIP_ESC;
        out[at++] = EO_SLIP_ESC_ESC;
    } else {
        out[at++] = byte;
    }
    return at;
}

size_t eo_link_encode(int type, int seq, int ack, const unsigned char *payload, size_t payload_length,
                      unsigned char *out)
{
    unsigned char header[3];
    unsigned int crc;
    size_t at = 0, i;

    if (payload_length > EO_LINK_MAX_PAYLOAD)
        return 0;
    header[0] = (unsigned char)type;
    header[1] = (unsigned char)seq;
    header[2] = (unsigned char)ack;

    /* The CRC runs over the header and the payload as one sequence (no copy: a 68000 Mac's stack is small). */
    crc = eo_crc16_update(eo_crc16_update(0xFFFF, header, 3), payload, payload_length);

    out[at++] = EO_SLIP_END;
    for (i = 0; i < 3; i++)
        at = eo_slip_put(out, at, header[i]);
    for (i = 0; i < payload_length; i++)
        at = eo_slip_put(out, at, payload[i]);
    at = eo_slip_put(out, at, (unsigned char)(crc >> 8));
    at = eo_slip_put(out, at, (unsigned char)(crc & 0xFF));
    out[at++] = EO_SLIP_END;
    return at;
}

void eo_link_decoder_init(EoLinkDecoder *decoder)
{
    decoder->length = 0;
    decoder->escaped = 0;
    decoder->overflowed = 0;
    decoder->bad_frames = 0;
}

/* Checks a complete frame in the buffer and copies it out. */
static int eo_link_finish(EoLinkDecoder *decoder, EoLinkFrame *frame)
{
    size_t length = decoder->length, i;
    unsigned int crc;

    if (decoder->overflowed || length < 5) {
        if (decoder->overflowed || length > 0)
            decoder->bad_frames++;
        return 0;
    }
    crc = ((unsigned int)decoder->buffer[length - 2] << 8) | decoder->buffer[length - 1];
    if (eo_crc16(decoder->buffer, length - 2) != crc) {
        decoder->bad_frames++;
        return 0;
    }
    frame->type = decoder->buffer[0];
    frame->seq = decoder->buffer[1];
    frame->ack = decoder->buffer[2];
    frame->payload_length = length - 5;
    for (i = 0; i < frame->payload_length; i++)
        frame->payload[i] = decoder->buffer[3 + i];
    return 1;
}

int eo_link_decode_byte(EoLinkDecoder *decoder, unsigned char byte, EoLinkFrame *frame)
{
    int complete = 0;

    if (byte == EO_SLIP_END) {
        complete = eo_link_finish(decoder, frame);
        decoder->length = 0;
        decoder->escaped = 0;
        decoder->overflowed = 0;
        return complete;
    }
    if (decoder->escaped) {
        decoder->escaped = 0;
        if (byte == EO_SLIP_ESC_END)
            byte = EO_SLIP_END;
        else if (byte == EO_SLIP_ESC_ESC)
            byte = EO_SLIP_ESC;
        /* Any other byte after ESC is a protocol error; keeping it lets the CRC reject the frame. */
    } else if (byte == EO_SLIP_ESC) {
        decoder->escaped = 1;
        return 0;
    }
    if (decoder->length >= EO_LINK_MAX_FRAME)
        decoder->overflowed = 1;
    else
        decoder->buffer[decoder->length++] = byte;
    return 0;
}
