/* SPDX-License-Identifier: MIT
 * CM5-U2B: exclusive, temporary RP1 I2C6 chip ID transaction.
 * AI-generated with OpenAI ChatGPT under the direction of Bjorn Hutmacher.
 * U3: bounded register reads and writes in temporary I2C sessions.
 */
#ifndef C790_I2C_PROBE_H
#define C790_I2C_PROBE_H
#include <stdint.h>

#define C790_I2C 0xf3088000u
#define C790_CTRL(p) (0xf30d8004u + 8u*((p)-34u))
#define C790_PAD(p) (0xf30f8004u + 4u*((p)-34u))
#define C790_RIO_IN 0xf30e8008u
#define C790_LIMIT 100000u
enum {
    C790_CON=0x00, C790_TAR=0x04, C790_DATA=0x10,
    C790_HCNT=0x14, C790_LCNT=0x18, C790_MASK=0x30,
    C790_RAW=0x34, C790_CLR=0x40, C790_ENABLE=0x6c,
    C790_STATUS=0x70, C790_TXFLR=0x74, C790_RXFLR=0x78,
    C790_ABRT=0x80, C790_EN_STATUS=0x9c, C790_TYPE=0xfc
};
struct c790_io {
    uint32_t (*read)(uint32_t);
    void (*write)(uint32_t, uint32_t);
};
enum c790_result {
    C790_OK, C790_BUSY, C790_CONFIG, C790_ENABLE_TIMEOUT,
    C790_BUS_LOW, C790_TRANSFER_ABORT, C790_TRANSFER_TIMEOUT,
    C790_WRONG_ID
};
struct c790_report {
    enum c790_result result;
    uint32_t raw, abort_source, status, tx, rx, type, id;
    int touched, restored;
};
static uint32_t c790_rd(const struct c790_io *io, unsigned reg)
{
    return io->read(C790_I2C+reg);
}
static void c790_wr(const struct c790_io *io, unsigned reg, uint32_t v)
{
    io->write(C790_I2C+reg,v);
}
static int c790_wait(const struct c790_io *io, unsigned reg,
                     uint32_t mask, uint32_t expected)
{
    unsigned i;
    for (i=0;i<C790_LIMIT;++i)
        if ((c790_rd(io,reg)&mask)==expected) return 1;
    return 0;
}
/* Each transaction owns the controller only until STOP and restoration.
 * With at most 18 commands, the 32-entry hardware FIFOs cannot overflow
 * from a correctly initialized idle controller. */
static struct c790_report c790_transfer(const struct c790_io *io,
    uint16_t reg, const uint8_t *out, unsigned outlen,
    uint8_t *in, unsigned inlen)
{
    static const unsigned regs[] = {
        C790_CON,C790_TAR,C790_HCNT,C790_LCNT,C790_MASK
    };
    static const uint32_t config[] = {0x63,0x0f,1600,1800,0};
    uint32_t saved[5], ctrl[2], pad[2];
    unsigned i, n;
    struct c790_report r = {0};
    r.result=C790_CONFIG;
    if (outlen>16 || inlen>16 || (!!outlen == !!inlen) ||
        (outlen && !out) || (inlen && !in)) return r;
    r.result=C790_BUSY;
    r.type=c790_rd(io,C790_TYPE);
    /* Only the observed idle, unclaimed hardware configuration is accepted.
     * GPIO34 is camera control; verify but never change it. */
    if (r.type!=0x44570140u ||
        c790_rd(io,C790_ENABLE)!=0 || c790_rd(io,C790_EN_STATUS)!=0 ||
        c790_rd(io,C790_STATUS)!=6 || c790_rd(io,C790_TXFLR)!=0 ||
        c790_rd(io,C790_RXFLR)!=0 || c790_rd(io,C790_RAW)!=0 ||
        c790_rd(io,C790_ABRT)!=0 ||
        (io->read(C790_CTRL(34))&31u)!=5 ||
        (io->read(C790_CTRL(51))&31u)!=31 ||
        (io->read(C790_CTRL(52))&31u)!=31 ||
        (io->read(C790_RIO_IN)&0x31u)!=0x31u)
        return r;
    for (i=0;i<2;++i) {
        ctrl[i]=io->read(C790_CTRL(38+i));
        pad[i]=io->read(C790_PAD(38+i));
        if (ctrl[i]!=0x9f || pad[i]!=0xd6) return r;
    }
    for (i=0;i<5;++i) saved[i]=c790_rd(io,regs[i]);
    r.touched=1;
    c790_wr(io,C790_MASK,0);
    for (i=0;i<4;++i) c790_wr(io,regs[i],config[i]);
    r.result=C790_CONFIG;
    for (i=0;i<5;++i)
        if (c790_rd(io,regs[i])!=config[i]) goto cleanup;
    /* Controller starts with pads physically output-disabled. FSEL=3
     * selects I2C6; use pull-up, input and Schmitt, slow slew, original
     * drive strength. Only then enable output, with open-drain I2C mux. */
    (void)c790_rd(io,C790_CLR);
    c790_wr(io,C790_ENABLE,1);
    r.result=C790_ENABLE_TIMEOUT;
    if (!c790_wait(io,C790_EN_STATUS,1,1)) goto cleanup;
    for (i=0;i<2;++i) {
        io->write(C790_PAD(38+i),0xda);
        io->write(C790_CTRL(38+i),0x83);
        if (io->read(C790_PAD(38+i))!=0xda ||
            io->read(C790_CTRL(38+i))!=0x83) {
            r.result=C790_CONFIG;
            goto cleanup;
        }
    }
    for (i=0;i<2;++i) {
        io->write(C790_PAD(38+i),0x5a);
        if (io->read(C790_PAD(38+i))!=0x5a) {
            r.result=C790_CONFIG;
            goto cleanup;
        }
    }
    r.result=C790_BUS_LOW;
    /* Wait for released SDA/SCL after switching pull resistors. */
    for (i=0;i<C790_LIMIT;++i)
        if ((io->read(C790_RIO_IN)&0x30u)==0x30u) break;
    if (i==C790_LIMIT) goto cleanup;
    if ((c790_rd(io,C790_STATUS)&0x21u) ||
        c790_rd(io,C790_TXFLR) || c790_rd(io,C790_RXFLR))
        goto cleanup;
    (void)c790_rd(io,C790_CLR);
    /* TC358743 7-bit address 0x0f; MSB-first 16-bit register address.
     * Payload values are little endian; the bridge handles auto-increment. */
    c790_wr(io,C790_DATA,reg>>8);
    c790_wr(io,C790_DATA,reg&255u);
    for (i=0;i<outlen;++i)
        c790_wr(io,C790_DATA,out[i]|(i+1==outlen?0x200u:0));
    for (i=0;i<inlen;++i)
        c790_wr(io,C790_DATA,0x100u|(i==0?0x400u:0)|
                (i+1==inlen?0x200u:0));
    r.result=C790_TRANSFER_TIMEOUT;
    n=0;
    for (i=0;i<C790_LIMIT;++i) {
        uint32_t raw=c790_rd(io,C790_RAW);
        if (raw & 0x4bu) { /* RX_UNDER, RX_OVER, TX_OVER, TX_ABRT */
            r.result=C790_TRANSFER_ABORT;
            goto cleanup;
        }
        if (n<inlen && c790_rd(io,C790_RXFLR))
            in[n++]=(uint8_t)c790_rd(io,C790_DATA);
        if (n==inlen && (raw&0x200u) && /* STOP_DET */
            !(c790_rd(io,C790_STATUS)&0x21u) &&
            !c790_rd(io,C790_TXFLR) && !c790_rd(io,C790_RXFLR)) {
            r.result=C790_OK;
            break;
        }
    }
cleanup:
    /* Record evidence BEFORE any abort or clear. No data FIFO reads here. */
    r.raw=c790_rd(io,C790_RAW);
    r.abort_source=c790_rd(io,C790_ABRT);
    r.status=c790_rd(io,C790_STATUS);
    r.tx=c790_rd(io,C790_TXFLR);
    r.rx=c790_rd(io,C790_RXFLR);
    if ((c790_rd(io,C790_ENABLE)&1u) &&
        ((r.status&0x21u)||r.tx)) {
        c790_wr(io,C790_ENABLE,3);
        (void)c790_wait(io,C790_ENABLE,2,0);
    }
    c790_wr(io,C790_ENABLE,0);
    r.restored=c790_wait(io,C790_EN_STATUS,1,0) &&
               c790_wait(io,C790_ENABLE,3,0);
    /* First disconnect outputs even when controller disable timed out. */
    for (i=0;i<2;++i) {
        io->write(C790_PAD(38+i),pad[i]|0x80u);
        io->write(C790_CTRL(38+i),ctrl[i]);
        io->write(C790_PAD(38+i),pad[i]);
        if (io->read(C790_PAD(38+i))!=pad[i] ||
            io->read(C790_CTRL(38+i))!=ctrl[i]) r.restored=0;
    }
    if (r.restored) {
        (void)c790_rd(io,C790_CLR);
        for (i=0;i<5;++i) c790_wr(io,regs[i],saved[i]);
        for (i=0;i<5;++i)
            if (c790_rd(io,regs[i])!=saved[i]) r.restored=0;
        if (c790_rd(io,C790_RAW)||c790_rd(io,C790_TXFLR)||
            c790_rd(io,C790_RXFLR)||c790_rd(io,C790_ABRT)||
            c790_rd(io,C790_STATUS)!=6) r.restored=0;
    }
    return r;
}
static struct c790_report c790_chip_id(const struct c790_io *io)
{
    uint8_t data[2];
    struct c790_report r=c790_transfer(io,0,0,0,data,2);
    if (r.result==C790_OK) {
        r.id=data[0]|((uint32_t)data[1]<<8);
        if (r.id&0xff00u) r.result=C790_WRONG_ID;
    }
    return r;
}
#endif
