/*
 * eo_link.h - the serial link between a classic Macintosh and the bridge (classic/bridge/eo_bridge.py).
 *
 * A Macintosh SE has no TCP/IP of its own. Over its modem port it talks this small link protocol to a bridge on a
 * modern machine, which holds the TCP connection to the game server and relays its bytes. The game protocol itself
 * runs on the Mac, unchanged: DATA frames carry the TCP stream's bytes as they are, so Verity's own packet code
 * encrypts, decrypts and frames EO packets just as the original client did over Winsock (LinkTransport.cpp).
 *
 * Wire format (classic/docs/LINK.md):
 *
 *   SLIP framing (RFC 1055): every frame ends with END (0xC0); END and ESC (0xDB) inside a frame are sent as
 *   ESC ESC_END (0xDB 0xDC) and ESC ESC_ESC (0xDB 0xDD). A frame is also preceded by END, which flushes line noise.
 *
 *   Inside the framing: type (1), seq (1), ack (1), payload (0..EO_LINK_MAX_PAYLOAD), CRC-16/CCITT-FALSE (2, big
 *   endian) over type, seq, ack and payload.
 *
 *   Reliability is stop-and-wait in each direction: every frame but ACK carries a sequence number and must be
 *   acknowledged (ack = the last sequence number received in order) before the next is sent; a frame unacknowledged
 *   after a timeout is sent again. A Mac drawing a frame may fall behind the serial port; a lost or damaged frame
 *   costs one retransmission, never the session.
 *
 * Portable C, no allocation.
 */
#ifndef EO_LINK_H
#define EO_LINK_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define EO_LINK_VERSION 1
#define EO_LINK_MAX_PAYLOAD 512
/* type, seq, ack, payload, crc: the largest frame before escaping. */
#define EO_LINK_MAX_FRAME (3 + EO_LINK_MAX_PAYLOAD + 2)
/* Worst case after escaping (every byte doubled) plus the leading and trailing END. */
#define EO_LINK_MAX_ENCODED (2 * EO_LINK_MAX_FRAME + 2)

#define EO_SLIP_END 0xC0
#define EO_SLIP_ESC 0xDB
#define EO_SLIP_ESC_END 0xDC
#define EO_SLIP_ESC_ESC 0xDD

/* Frame types. Every type but ACK is sequenced and acknowledged. */
enum EoLinkType {
    EO_LINK_HELLO = 1,     /* Mac -> bridge: link version (1), largest payload it accepts (2, big endian), mode (1) */
    EO_LINK_HELLO_OK = 2,  /* bridge -> Mac: link version (1), largest payload (2), bridge name (text) */
    EO_LINK_OPEN = 3,      /* Mac -> bridge: open the TCP connection to the bridge's configured game server */
    EO_LINK_OPENED = 4,    /* bridge -> Mac: the connection is up */
    EO_LINK_CLOSED = 5,    /* either way: the connection is down; payload is a reason (text) */
    EO_LINK_DATA = 6,      /* either way: bytes of the TCP stream, as they are */
    EO_LINK_ACK = 7        /* either way: acknowledges `ack`; never sequenced, never acknowledged */
};

/* HELLO's mode byte (after the payload size): relay, the only mode: DATA frames carry the game's TCP bytes. */
enum EoLinkMode {
    EO_LINK_MODE_RELAY = 0
};

/* The largest payload worth sending at a line rate: at 2400 bps a 64-byte frame takes a third of a second, so a
 * damaged one costs little to resend; faster lines take bigger frames. */
#define EO_LINK_PAYLOAD_FOR_BAUD(baud) ((baud) <= 2400L ? 64 : (baud) <= 9600L ? 256 : EO_LINK_MAX_PAYLOAD)

typedef struct EoLinkFrame {
    int type;
    int seq;
    int ack;
    unsigned char payload[EO_LINK_MAX_PAYLOAD];
    size_t payload_length;
} EoLinkFrame;

/* The receiving half of the SLIP decoder: fed one byte at a time, it completes a frame at each END. */
typedef struct EoLinkDecoder {
    unsigned char buffer[EO_LINK_MAX_FRAME];
    size_t length;
    int escaped;
    int overflowed;
    unsigned long bad_frames; /* CRC failures, runts and overlong frames, for the status line */
} EoLinkDecoder;

/* CRC-16/CCITT-FALSE: polynomial 0x1021, initial 0xFFFF, no reflection, no final xor. */
unsigned int eo_crc16(const unsigned char *data, size_t length);
/* Continues a CRC over more bytes: eo_crc16(a then b) == eo_crc16_update(eo_crc16(a), b). */
unsigned int eo_crc16_update(unsigned int crc, const unsigned char *data, size_t length);

/* Encodes one frame, framed and escaped, into out (at least EO_LINK_MAX_ENCODED bytes). Returns its length, or 0
 * when the payload is too long. */
size_t eo_link_encode(int type, int seq, int ack, const unsigned char *payload, size_t payload_length,
                      unsigned char *out);

void eo_link_decoder_init(EoLinkDecoder *decoder);

/* Feeds one received byte. Returns 1 when it completed a valid frame (written to frame), 0 otherwise. Damaged
 * frames are dropped and counted; the sender's retransmission recovers them. */
int eo_link_decode_byte(EoLinkDecoder *decoder, unsigned char byte, EoLinkFrame *frame);

#ifdef __cplusplus
}
#endif

#endif /* EO_LINK_H */
