/*

Module:  test_duty_cycle.c

Function:
	Host unit tests for DutyCycleReq: the wait between uplinks at every
	rate, at a slow and a fast data rate.

Copyright and License:
	See LICENSE file accompanying this project.

Author:
	Terry Moore, MCCI Corporation	December 2026

Description:
	Runs against the real core, compiled for the region given to make,
	with hal_stub.c in place of the Arduino HAL. Times are summed in 64
	bits from short steps, because the longest wait the network can ask
	for is more than a signed 32-bit os time can hold. The LMIC cuts such
	a wait short; the test allows it 15 minutes less than 2^31 ticks.
	Exit status is the number of failed checks.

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

#define TICKS	((u4_t) LMIC_OSTICKS_PER_SEC)
#define STEP	(1800u * TICKS)

enum { DEVADDR = 0x26011234, LEN_HDR = 8, LEN_MIC = 4 };

static const u1_t kNwkSKey[16] = {
	0x2B, 0x7E, 0x15, 0x16, 0x28, 0xAE, 0xD2, 0xA6,
	0xAB, 0xF7, 0x15, 0x88, 0x09, 0xCF, 0x4F, 0x3C
};
static const u1_t kAppSKey[16] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16 };

static uint64_t s_base;		// ticks at s_last
static u4_t s_last;
static uint64_t s_txStart;	// time of the last EV_TXSTART
static ostime_t s_airtime;	// and its airtime
static volatile int s_txComplete;

// ticks since start, in 64 bits. Must be called at least once each 2^32 ticks.
static uint64_t now64(void) {
	u4_t const t = (u4_t)os_getTime();
	s_base += (u4_t)(t - s_last);
	s_last = t;
	return s_base;
}

static void onEvent_(void *pUserData, ev_t ev) {
	LMIC_UNREFERENCED_PARAMETER(pUserData);
	if (ev == EV_TXSTART) {
		s_txStart = now64();
		s_airtime = calcAirTime(LMIC.rps, LMIC.dataLen);
	}
	if (ev == EV_TXCOMPLETE)
		s_txComplete = 1;
}

static void startSession(dr_t dr) {
	hal_stub_startLmic();
	hal_stub_setRadioAutoComplete(1);
	s_last = (u4_t)os_getTime();
	s_base = 0;
	LMIC_registerEventCb(onEvent_, NULL);
	LMIC_setSession(0x13, DEVADDR, (xref2u1_t)kNwkSKey, (xref2u1_t)kAppSKey);
	LMIC_setLinkCheckMode(0);
	LMIC_setAdrMode(0);
	LMIC_setDrTxpow(dr, KEEP_TXPOW);
}

// arm the stub with a downlink that holds only DutyCycleReq.
static void armDutyCycleReq(u1_t rate) {
	u1_t buf[LEN_HDR + 2 + LEN_MIC];
	unsigned const n = LEN_HDR + 2;

	buf[0] = HDR_FTYPE_DADN | HDR_MAJOR_V1;
	os_wlsbf4(buf + 1, DEVADDR);
	buf[5] = 2;
	os_wlsbf2(buf + 6, (u2_t)LMIC.seqnoDn);
	buf[LEN_HDR] = MCMD_DutyCycleReq;
	buf[LEN_HDR + 1] = rate;
	memset(AESaux, 0, 16);
	AESaux[0] = 0x49;
	AESaux[5] = 1;
	os_wlsbf4(AESaux + 6, DEVADDR);
	os_wlsbf4(AESaux + 10, LMIC.seqnoDn);
	AESaux[15] = (u1_t)n;
	memcpy(AESkey, kNwkSKey, 16);
	os_wmsbf4(buf + n, os_aes(AES_MIC, buf, (u2_t)n));
	hal_stub_setRxFrame(buf, sizeof buf, 0);
}

// send one uplink and run until it's done, for at most 3 days.
static void uplink(void) {
	static const u1_t data[1] = { 0x55 };
	uint64_t const tEnd = now64() + (uint64_t)3 * 86400u * TICKS;

	// a MAC answer goes out in an uplink of its own; let it finish.
	while ((LMIC.opmode & (OP_TXDATA | OP_POLL | OP_TXRXPEND)) != 0 && now64() < tEnd)
		hal_stub_runUntil((u4_t)os_getTime() + TICKS);

	s_txComplete = 0;
	CHECK(LMIC_setTxData2(1, (xref2u1_t)data, sizeof data, 0) == 0);
	while (! s_txComplete && now64() < tEnd)
		hal_stub_runUntilStop((u4_t)os_getTime() + STEP, &s_txComplete);
	CHECK(s_txComplete);
}

static void testRate(dr_t dr, u1_t rate) {
	startSession(dr);
	armDutyCycleReq(rate);
	uplink();
	CHECK(LMIC.globalDutyRate == rate);
	uplink();
	uint64_t const t0 = s_txStart;
	uint64_t const asked = (uint64_t)s_airtime << rate;
	uint64_t const limit = (UINT64_C(1) << 31) - 15 * 60 * (uint64_t)TICKS;
	uint64_t const need = asked < limit ? asked : limit;
	uplink();
	uint64_t const wait = s_txStart - t0;

	// EV_TXSTART comes a little before or after the time the LMIC planned.
	if (wait + TICKS / 10 < need) {
		++s_failures;
		printf("FAIL DR%u rate %u: waited %.0f s, need %.0f s\n",
			dr, rate, (double)wait / TICKS, (double)need / TICKS);
	}
	// at high rates nothing else sets the wait; allow a minute.
	if (rate >= 11 && wait > asked + 60u * TICKS) {
		++s_failures;
		printf("FAIL DR%u rate %u: waited %.0f s, need only %.0f s\n",
			dr, rate, (double)wait / TICKS, (double)asked / TICKS);
	}
}

int main(void) {
#if CFG_as923
	dr_t const drSlow = LORAWAN_DR2;	// the dwell limit is on at start
#else
	dr_t const drSlow = LORAWAN_DR0;
#endif
#if defined(CFG_us915)
	dr_t const drFast = LORAWAN_DR3;
#else
	dr_t const drFast = LORAWAN_DR5;
#endif

	for (u1_t rate = 0; rate < 16; ++rate) {
		testRate(drSlow, rate);
		testRate(drFast, rate);
	}

	if (s_failures == 0)
		printf("test_duty_cycle: all passed\n");
	return s_failures;
}
