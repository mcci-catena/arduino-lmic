/*

Module:  test_class_c.c

Function:
	Host unit tests for Class C: turning it on and off, receiving in the
	continuous window, and uplinks that start while Class C is on.

Copyright and License:
	See LICENSE file accompanying this project.

Author:
	Terry Moore, MCCI Corporation	December 2026

Description:
	Runs against the real core, compiled for the region given to make
	with LMIC_ENABLE_class_c=1, with hal_stub.c in place of the Arduino
	HAL. Exit status is the number of failed checks.

*/

#include "hal_stub.h"
#include "lmic.h"
#include "lmic_bandplan.h"
#include "lmic_aes_api.h"

#include <stdio.h>
#include <string.h>

static int s_failures;

#define CHECK(cond) do {							\
	if (!(cond)) {								\
		++s_failures;							\
		printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);		\
	}									\
} while (0)

#define CHECK_EQ(a, b) do {							\
	long long const a_ = (long long)(a), b_ = (long long)(b);		\
	if (a_ != b_) {								\
		++s_failures;							\
		printf("FAIL %s:%d: %s == %s: %lld != %lld\n",			\
			__FILE__, __LINE__, #a, #b, a_, b_);			\
	}									\
} while (0)

#define TICKS	((u4_t) LMIC_OSTICKS_PER_SEC)

enum {
	DEVADDR = 0x26011234,
	LEN_HDR = 8,		// MHDR, DevAddr, FCtrl, FCnt
	LEN_MIC = 4,
	SKIP_RX1 = 0,		// hal_stub_setRxFrame(): deliver in RX1
};

static const u1_t kNwkSKey[16] = {
	0x2B, 0x7E, 0x15, 0x16, 0x28, 0xAE, 0xD2, 0xA6,
	0xAB, 0xF7, 0x15, 0x88, 0x09, 0xCF, 0x4F, 0x3C
};
static const u1_t kAppSKey[16] = {
	0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08,
	0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x10
};
static const u1_t kData[1] = { 0x55 };

static volatile int s_nTxStart, s_nTxComplete, s_nRxComplete;
static volatile int s_stop;
static int s_sendOnTxComplete, s_sendOnRxComplete;

static void onEvent_(void *pUserData, ev_t ev) {
	LMIC_UNREFERENCED_PARAMETER(pUserData);
	if (ev == EV_TXSTART)
		++s_nTxStart;
	if (ev == EV_TXCOMPLETE) {
		++s_nTxComplete;
		s_stop = 1;
		if (s_sendOnTxComplete) {
			s_sendOnTxComplete = 0;
			CHECK_EQ(LMIC_setTxData2(1, (xref2u1_t)kData, sizeof kData, 0), 0);
		}
	}
	if (ev == EV_RXCOMPLETE) {
		++s_nRxComplete;
		if (s_sendOnRxComplete) {
			s_sendOnRxComplete = 0;
			CHECK_EQ(LMIC_setTxData2(1, (xref2u1_t)kData, sizeof kData, 0), 0);
		}
	}
}

// build an unconfirmed downlink on port 1 with FCnt LMIC.seqnoDn and no ACK
// bit. The payload isn't encrypted; the tests don't read it.
static unsigned buildDownlink(u1_t *buf, unsigned nPayload) {
	u4_t const fcnt = LMIC.seqnoDn;
	unsigned n;

	buf[0] = HDR_FTYPE_DADN | HDR_MAJOR_V1;
	os_wlsbf4(buf + 1, DEVADDR);
	buf[5] = 0;
	os_wlsbf2(buf + 6, (u2_t)fcnt);
	n = LEN_HDR;
	buf[n++] = 1;
	for (unsigned i = 0; i < nPayload; ++i)
		buf[n++] = (u1_t)i;

	memset(AESaux, 0, 16);
	AESaux[0] = 0x49;
	AESaux[5] = 1;
	os_wlsbf4(AESaux + 6, DEVADDR);
	os_wlsbf4(AESaux + 10, fcnt);
	AESaux[15] = (u1_t)n;
	memcpy(AESkey, kNwkSKey, 16);
	os_wmsbf4(buf + n, os_aes(AES_MIC, buf, (u2_t)n));
	return n + LEN_MIC;
}

static void runFor(u4_t secs) {
	hal_stub_runUntil((u4_t)os_getTime() + secs * TICKS);
}

// run until EV_TXCOMPLETE number nWant, or for secs.
static void runUntilTxComplete(int nWant, u4_t secs) {
	u4_t const tEnd = (u4_t)os_getTime() + secs * TICKS;

	while (s_nTxComplete < nWant && (s4_t)(tEnd - (u4_t)os_getTime()) > 0) {
		s_stop = 0;
		hal_stub_runUntilStop(tEnd, &s_stop);
	}
}

// a new ABP session with Class C on and the receiver listening.
static void startSession(void) {
	hal_stub_startLmic();
	hal_stub_setRadioAutoComplete(1);
	hal_stub_setRxFrameTicks(0);
	LMIC_registerEventCb(onEvent_, NULL);
	LMIC_setSession(0x13, DEVADDR, (xref2u1_t)kNwkSKey, (xref2u1_t)kAppSKey);
	LMIC_setLinkCheckMode(0);
	LMIC_setAdrMode(0);
#if CFG_as923
	LMIC_setDrTxpow(LORAWAN_DR2, KEEP_TXPOW);
#endif
	s_nTxStart = s_nTxComplete = s_nRxComplete = 0;
	s_sendOnTxComplete = s_sendOnRxComplete = 0;

	CHECK(LMIC_enableClassC(1));
	runFor(1);
	CHECK(LMIC.classC.flags.f.fEnabled);
	CHECK(hal_stub_isRxContinuous());
}

// deliver one Class C downlink; return the number of EV_RXCOMPLETE events it caused.
static int classCDownlink(void) {
	u1_t buf[32];
	int const n0 = s_nRxComplete;
	unsigned const n = buildDownlink(buf, 2);

	if (! hal_stub_deliverRxContinuous(buf, n))
		return -1;
	runFor(1);
	return s_nRxComplete - n0;
}

// turning Class C on twice leaves it on; turning it off turns it off.
static void testEnable(void) {
	printf("  enable and disable\n");
	startSession();
	CHECK_EQ(classCDownlink(), 1);

	CHECK(LMIC_enableClassC(1));
	runFor(1);
	CHECK(LMIC.classC.flags.f.fEnabled);
	CHECK_EQ(classCDownlink(), 1);

	CHECK(LMIC_enableClassC(0));
	runFor(1);
	CHECK(! LMIC.classC.flags.f.fEnabled);
	CHECK(! hal_stub_isRxContinuous());

	// and from off: off stays off, on turns it on.
	startSession();
	CHECK(LMIC_enableClassC(0));
	runFor(1);
	if (LMIC.classC.flags.f.fEnabled) {
		// the line above failed to turn it off; say so once.
		CHECK(! LMIC.classC.flags.f.fEnabled);
	} else {
		CHECK(LMIC_enableClassC(0));
		runFor(1);
		CHECK(! LMIC.classC.flags.f.fEnabled);
		CHECK(LMIC_enableClassC(1));
		runFor(1);
		CHECK(LMIC.classC.flags.f.fEnabled);
		CHECK_EQ(classCDownlink(), 1);
	}
}

// a frame that arrives after LMIC_enableClassC() is called, and before the
// LMIC has acted on the call, is still received.
static void testRequestWhileListening(void) {
	u1_t buf[32];
	unsigned n;

	printf("  request while listening\n");
	startSession();
	n = buildDownlink(buf, 2);
	CHECK(LMIC_enableClassC(1));
	CHECK(hal_stub_deliverRxContinuous(buf, n));
	runFor(1);
	CHECK_EQ(s_nRxComplete, 1);
	CHECK(LMIC.classC.flags.f.fEnabled);
}

// a confirmed uplink answered in RX1 by a frame without ACK is sent again,
// and ends with EV_TXCOMPLETE. The downlink lasts airSecsX10 / 10 seconds,
// so the retry time, a random 0 to 3 s after the receive window opened,
// has often passed when the frame ends.
static void testConfirmedNoAck(unsigned airSecsX10) {
	u1_t buf[32];
	unsigned n;
	int nHung = 0, nDeaf = 0;
	enum { N_TRIES = 1000 };

	printf("  confirmed uplink, RX1 downlink without ACK lasting %u.%u s\n", airSecsX10 / 10, airSecsX10 % 10);
	for (int i = 0; i < N_TRIES; ++i) {
		startSession();
		// a different random sequence each try.
		for (int k = 0; k < i; ++k)
			(void) os_getRndU1();
		n = buildDownlink(buf, 2);
		hal_stub_setRxFrame(buf, n, SKIP_RX1);
		hal_stub_setRxFrameTicks(airSecsX10 * TICKS / 10);
		CHECK_EQ(LMIC_setTxData2(1, (xref2u1_t)kData, sizeof kData, 1), 0);
		runUntilTxComplete(1, 6 * 3600);
		if (s_nTxComplete != 1) {
			++nHung;
			if (nHung == 1)
				printf("    try %d: no EV_TXCOMPLETE in 6 h; EV_TXSTART count %d, opmode 0x%x, next job in %ld ms\n",
					i, s_nTxStart, (unsigned)LMIC.opmode,
					(long)osticks2ms(os_queryNextJobTicks()));
		} else {
			// and the receiver listens again afterwards.
			runFor(10);
			if (! hal_stub_isRxContinuous()) {
				if (nDeaf++ == 0)
					printf("    try %d: not listening: opmode 0x%x txrxFlags 0x%x radio.state 0x%x dr %d txCnt %d txstart %d next job %ld ms\n", i, (unsigned)LMIC.opmode, (unsigned)LMIC.txrxFlags, (unsigned)LMIC.radio.state, LMIC.datarate, LMIC.txCnt, s_nTxStart, (long)osticks2ms(os_queryNextJobTicks()));
			}
		}
	}
	CHECK_EQ(nDeaf, 0);
	printf("    %d of %d tries got no EV_TXCOMPLETE\n", nHung, N_TRIES);
	CHECK_EQ(nHung, 0);
}

// an uplink queued from the EV_TXCOMPLETE handler, after a downlink in RX1,
// is sent.
static void testSendFromTxComplete(void) {
	u1_t buf[32];
	unsigned n;

	printf("  uplink queued in EV_TXCOMPLETE after an RX1 downlink\n");
	startSession();
	n = buildDownlink(buf, 2);
	hal_stub_setRxFrame(buf, n, SKIP_RX1);
	s_sendOnTxComplete = 1;
	CHECK_EQ(LMIC_setTxData2(1, (xref2u1_t)kData, sizeof kData, 0), 0);
	runUntilTxComplete(2, 6 * 3600);
	CHECK_EQ(s_nTxComplete, 2);
	if (s_nTxComplete != 2)
		printf("    EV_TXSTART count %d, opmode 0x%x\n", s_nTxStart, (unsigned)LMIC.opmode);
}

// an uplink queued from the EV_RXCOMPLETE handler of a Class C downlink is sent.
static void testSendFromRxComplete(void) {
	printf("  uplink queued in EV_RXCOMPLETE of a Class C downlink\n");
	startSession();
	s_sendOnRxComplete = 1;
	CHECK_EQ(classCDownlink(), 1);
	runUntilTxComplete(1, 6 * 3600);
	CHECK_EQ(s_nTxComplete, 1);
	if (s_nTxComplete != 1)
		printf("    EV_TXSTART count %d, opmode 0x%x\n", s_nTxStart, (unsigned)LMIC.opmode);
	// and the receiver listens again afterwards.
	runFor(10);
	CHECK(hal_stub_isRxContinuous());
}

int main(void) {
	testEnable();
	testRequestWhileListening();
	testConfirmedNoAck(0);
	testConfirmedNoAck(15);
	testSendFromTxComplete();
	testSendFromRxComplete();

	if (s_failures == 0)
		printf("test_class_c: all passed\n");
	else
		printf("test_class_c: %d checks failed\n", s_failures);
	return s_failures;
}
