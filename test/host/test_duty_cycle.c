/*

Module:  test_duty_cycle.c

Function:
	Host unit tests for DutyCycleReq: the wait between uplinks at every
	rate, at a slow and a fast data rate; and a save and restore of the
	session state with the longest wait pending.

Copyright and License:
	See LICENSE file accompanying this project.

Author:
	Terry Moore, MCCI Corporation	December 2026

Description:
	Runs against the real core, compiled for the region given to make,
	with hal_stub.c in place of the Arduino HAL. Times are summed in 64
	bits from short steps, because the longest wait the network can ask
	for is more than a signed 32-bit os time can hold. The LMIC cuts such
	a wait short; the test allows it 15 minutes less than 2^31 ticks. In
	US915 and AS923 no wait here is that long, so the tests there check
	that the limit changes nothing. Exit status is the number of failed
	checks.

*/

#include "hal_stub.h"
#include "lmic.h"
#include "lmic_bandplan.h"
#include "lmic_aes_api.h"
#include "lmic_session_state.h"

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
#define LIMIT	((UINT64_C(1) << 31) - 15 * 60 * (uint64_t)TICKS)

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

// send one uplink of nData bytes and run until it's done, for at most 3 days.
static void uplink(u1_t nData) {
	static const u1_t data[MAX_LEN_PAYLOAD] = { 0x55 };
	uint64_t const tEnd = now64() + (uint64_t)3 * 86400u * TICKS;

	// a MAC answer goes out in an uplink of its own; let it finish.
	while ((LMIC.opmode & (OP_TXDATA | OP_POLL | OP_TXRXPEND)) != 0 && now64() < tEnd)
		hal_stub_runUntil((u4_t)os_getTime() + TICKS);

	s_txComplete = 0;
	CHECK(LMIC_setTxData2(1, (xref2u1_t)data, nData, 0) == 0);
	while (! s_txComplete && now64() < tEnd)
		hal_stub_runUntilStop((u4_t)os_getTime() + STEP, &s_txComplete);
	CHECK(s_txComplete);
}

// the longest payload at a data rate.
static u1_t maxPayload(dr_t dr) {
	unsigned const frame = LMICbandplan_maxFrameLen(dr);

	return (u1_t)((frame < MAX_LEN_FRAME ? frame : MAX_LEN_FRAME) - LEN_HDR - 1 - LEN_MIC);
}

// set the rate, then send an uplink that the next one must wait for.
// Returns the wait that the network asked for.
static uint64_t startWait(dr_t dr, u1_t rate, u1_t nData) {
	startSession(dr);
	armDutyCycleReq(rate);
	uplink(nData);
	CHECK(LMIC.globalDutyRate == rate);
	uplink(nData);
	return (uint64_t)s_airtime << rate;
}

static void checkWait(const char *pWhat, dr_t dr, u1_t rate, uint64_t wait, uint64_t asked) {
	uint64_t const need = asked < LIMIT ? asked : LIMIT;

	// EV_TXSTART comes a little before or after the time the LMIC planned.
	// At high rates nothing else sets the wait, so it has an upper limit
	// too; allow a minute.
	if (wait + TICKS / 10 < need || (rate >= 11 && wait > asked + 60u * TICKS)) {
		++s_failures;
		printf("FAIL %s DR%u rate %u: waited %.0f s; asked %.0f s, limit %.0f s\n",
			pWhat, dr, rate, (double)wait / TICKS,
			(double)asked / TICKS, (double)LIMIT / TICKS);
	}
}

static void testRate(dr_t dr, u1_t rate, u1_t nData) {
	uint64_t const asked = startWait(dr, rate, nData);
	uint64_t const t0 = s_txStart;

	uplink(nData);
	checkWait("wait", dr, rate, s_txStart - t0, asked);
}

// save the state with a wait pending, reset, restore, and send.
static void testRestore(dr_t dr, u1_t rate) {
	u1_t blob[LMIC_SESSION_STATE_SIZE];
	uint64_t const asked = startWait(dr, rate, 1);
	uint64_t const t0 = s_txStart;

	// let the transaction finish, then save.
	while ((LMIC.opmode & OP_TXRXPEND) != 0)
		hal_stub_runUntil((u4_t)os_getTime() + TICKS);
	uint64_t const before = now64() - t0;
	CHECK(LMIC_saveSessionState(blob, sizeof blob, NULL, 0) == LMIC_SESSION_STATE_OK);

	startSession(dr);
	CHECK(LMIC_restoreSessionState(blob, sizeof blob) == LMIC_SESSION_STATE_OK);
	uint64_t const t1 = now64();
	uplink(1);
	checkWait("restored wait", dr, rate, before + (s_txStart - t1), asked);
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
		testRate(drSlow, rate, 1);
		testRate(drFast, rate, 1);
	}

	// the longest frames, at the rates that can reach the limit.
	for (u1_t rate = 13; rate < 16; ++rate) {
		testRate(drSlow, rate, maxPayload(drSlow));
		testRate(drSlow + 1, rate, maxPayload(drSlow + 1));
	}

#if LMIC_OSTICKS_PER_SEC == 62500
	// be sure that the waits above fall on both sides of the limit. A
	// slower tick has a higher limit.
	CHECK(startWait(drFast, 15, 1) < LIMIT);
# if CFG_as923 || defined(CFG_us915)
	CHECK(startWait(drSlow, 15, maxPayload(drSlow)) < LIMIT);
# else
	CHECK(startWait(drSlow, 15, 1) > LIMIT);
	CHECK(startWait(drSlow, 14, 1) < LIMIT);
# endif
# if CFG_eu868
	CHECK(startWait(drSlow, 14, maxPayload(drSlow)) > LIMIT);
	CHECK(startWait(drSlow + 1, 15, maxPayload(drSlow + 1)) > LIMIT);
# endif
#endif // 16 us tick

	testRestore(drSlow, 14);
	testRestore(drSlow, 15);

	if (s_failures == 0)
		printf("test_duty_cycle: all passed\n");
	return s_failures;
}
