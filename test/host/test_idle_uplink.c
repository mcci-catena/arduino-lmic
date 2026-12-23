/*

Module:  test_idle_uplink.c

Function:
	Host unit tests for an uplink after a long idle time (#1206).

Copyright and License:
	See LICENSE file accompanying this project.

Author:
	Terry Moore, MCCI Corporation	December 2026

Description:
	Runs against the real core, compiled for the region given to make,
	with hal_stub.c in place of the Arduino HAL. The clock moves without
	a call to the LMIC, as in a device that sleeps when the LMIC has no
	job queued. Exit status is the number of failed checks.

*/

#include "hal_stub.h"
#include "lmic.h"
#include "lmic_bandplan.h"
#include "lmic_session_state.h"

#include <stdio.h>

static int s_failures;

#define CHECK(cond) do {							\
	if (!(cond)) {								\
		++s_failures;							\
		printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);		\
	}									\
} while (0)

#define TICKS	((u4_t) LMIC_OSTICKS_PER_SEC)
#define HOUR	((uint64_t)3600 * TICKS)

#if CFG_as923
# define DR_SLOW	LORAWAN_DR2	// the dwell limit is on at start
#else
# define DR_SLOW	LORAWAN_DR0
#endif
#define DR_FAST		LORAWAN_DR3

static const u1_t kKey[16] = {
	0x2B, 0x7E, 0x15, 0x16, 0x28, 0xAE, 0xD2, 0xA6,
	0xAB, 0xF7, 0x15, 0x88, 0x09, 0xCF, 0x4F, 0x3C
};
static u1_t s_data[1] = { 0x55 };

static uint64_t s_base;		// ticks at s_last
static u4_t s_last;
static uint64_t s_txStart;	// time of the last EV_TXSTART
static uint64_t s_joinDelay;	// longest delay of a first join after 10 to 19 h
static volatile int s_txStarted;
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
		s_txStarted = 1;
	}
	if (ev == EV_TXCOMPLETE)
		s_txComplete = 1;
}

static void start(void) {
	hal_stub_startLmic();
	hal_stub_setRadioAutoComplete(1);
	s_last = (u4_t)os_getTime();
	s_base = 0;
	LMIC_registerEventCb(onEvent_, NULL);
}

static void startSession(dr_t dr) {
	start();
	LMIC_setSession(0x13, 0x26011234, (xref2u1_t)kKey, (xref2u1_t)kKey);
	LMIC_setLinkCheckMode(0);
	LMIC_setAdrMode(0);
	LMIC_setDrTxpow(dr, KEEP_TXPOW);
}

// run until *pStop is set, for at most 2 days.
static void runUntilSet(const volatile int *pStop) {
	uint64_t const tEnd = now64() + 48 * HOUR;

	while (! *pStop && now64() < tEnd)
		hal_stub_runUntilStop((u4_t)os_getTime() + 1800u * TICKS, pStop);
	CHECK(*pStop);
}

// send one uplink, and return the ticks from the request to its start.
static uint64_t uplink(void) {
	uint64_t const t0 = now64();

	s_txStarted = s_txComplete = 0;
	CHECK(LMIC_setTxData2(1, s_data, sizeof s_data, 0) == 0);
	runUntilSet(&s_txComplete);
	return s_txStart - t0;
}

// move the clock with no call to the LMIC.
static void sleepTicks(uint64_t ticks) {
	while (ticks != 0) {
		u4_t const step = ticks > HOUR ? (u4_t)HOUR : (u4_t)ticks;
		hal_stub_advanceTicks(step);
		(void) now64();
		ticks -= step;
	}
}

static void checkSoon(const char *pWhat, uint64_t idle, uint64_t wait, unsigned maxSec) {
	if (wait > (uint64_t)maxSec * TICKS) {
		++s_failures;
		printf("FAIL %s: %.2f h idle, then waited %.0f s\n",
			pWhat, (double)idle / HOUR, (double)wait / TICKS);
	}
}

static void testIdle(uint64_t idle) {
	u1_t blob[LMIC_SESSION_STATE_SIZE];

	startSession(DR_FAST);
	sleepTicks(idle);
	checkSoon("first uplink", idle, uplink(), 60);

	startSession(DR_FAST);
	uplink();
	sleepTicks(idle);
	checkSoon("second uplink", idle, uplink(), 60);
	sleepTicks(idle);
	checkSoon("third uplink", idle, uplink(), 60);

	// an uplink canceled while it waits for the first one's duty cycle.
	startSession(DR_FAST);
	uplink();
	CHECK(LMIC_setTxData2(1, s_data, sizeof s_data, 0) == 0);
	LMIC_clrTxData();
	sleepTicks(idle);
	checkSoon("uplink after a canceled one", idle, uplink(), 60);

	// a save after the idle time, then a restore.
	startSession(DR_FAST);
	uplink();
	sleepTicks(idle);
	CHECK(LMIC_saveSessionState(blob, sizeof blob, NULL, 0) == LMIC_SESSION_STATE_OK);
	startSession(DR_FAST);
	CHECK(LMIC_restoreSessionState(blob, sizeof blob) == LMIC_SESSION_STATE_OK);
	checkSoon("uplink after save and restore", idle, uplink(), 60);

#if !defined(DISABLE_JOIN)
	start();
	sleepTicks(idle);
	uint64_t const t0 = now64();
	s_txStarted = 0;
	LMIC_startJoining();
	runUntilSet(&s_txStarted);
	checkSoon("join", idle, s_txStart - t0, 120);
	if (idle >= 10 * HOUR && idle <= 19 * HOUR && s_txStart - t0 > s_joinDelay)
		s_joinDelay = s_txStart - t0;
#endif
}

// a wait still running must not be cut short, with or without idle time in it,
// and must have ended after it.
static void testWaitKept(u1_t rate) {
	uint64_t t0, full;

	startSession(DR_SLOW);
	uplink();
	LMIC.globalDutyRate = rate;
	uplink();
	t0 = s_txStart;
	uplink();
	full = s_txStart - t0;
	if (full < 60 * TICKS)
		return;		// no duty cycle in this region.

	for (unsigned eighths = 2; eighths <= 10; eighths += 2) {
		startSession(DR_SLOW);
		uplink();
		LMIC.globalDutyRate = rate;
		uplink();
		t0 = s_txStart;
		sleepTicks(full / 8 * eighths);
		uplink();
		uint64_t const wait = s_txStart - t0;
		uint64_t const need = eighths < 8 ? full : full / 8 * eighths;

		// allow for the random delay after an uplink.
		if (wait + 5 * TICKS < need || wait > need + 30 * TICKS) {
			++s_failures;
			printf("FAIL rate %u: slept %u/8 of a wait of %.0f s, sent after %.0f s\n",
				rate, eighths, (double)full / TICKS, (double)wait / TICKS);
		}
	}
}

// a wait restored from a saved state must run its full time, also when the
// device has been up for hours before the restore.
static void testRestoreLate(uint64_t idle) {
	u1_t blob[LMIC_SESSION_STATE_SIZE];

	startSession(DR_SLOW);
	uplink();
	LMIC.globalDutyRate = 12;	// over 10 minutes at any data rate
	uplink();
	CHECK(LMIC_saveSessionState(blob, sizeof blob, NULL, 0) == LMIC_SESSION_STATE_OK);

	startSession(DR_SLOW);
	sleepTicks(idle);
	CHECK(LMIC_restoreSessionState(blob, sizeof blob) == LMIC_SESSION_STATE_OK);
	uint64_t const wait = uplink();
	if (wait < 600 * TICKS || wait > 3 * HOUR) {
		++s_failures;
		printf("FAIL restore %.2f h after reset: waited %.0f s\n",
			(double)idle / HOUR, (double)wait / TICKS);
	}
}

int main(void) {
	uint64_t const wrap = UINT64_C(1) << 32;

	for (unsigned h = 1; h <= 40; ++h)
		testIdle(h * HOUR);

	// either side of the times at which the clock's sign and value repeat.
	for (int s = -120; s <= 120; s += 5) {
		testIdle(wrap / 2 + (int64_t)s * TICKS);
		testIdle(wrap + (int64_t)s * TICKS);
	}

#if !defined(DISABLE_JOIN) && CFG_LMIC_EU_like
	// the random delay before a first join, which spreads out devices that
	// start together, must survive the idle time.
	CHECK(s_joinDelay > TICKS);
#endif

	for (unsigned h = 0; h <= 24; h += 2)
		testRestoreLate(h * HOUR);

	testWaitKept(0);
	testWaitKept(12);
	testWaitKept(15);

	if (s_failures == 0)
		printf("test_idle_uplink: all passed\n");
	return s_failures == 0 ? 0 : 1;
}
