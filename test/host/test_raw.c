/*

Module:  test_raw.c

Function:
	Host unit tests for raw (non-LoRaWAN) radio use after a long idle
	time, alone and between LoRaWAN uplinks (#1206).

Copyright and License:
	See LICENSE file accompanying this project.

Author:
	Terry Moore, MCCI Corporation	December 2026

Description:
	Drives the radio as examples/raw does, with os_radio() and
	os_radio_v2(), against the real core and SX127x driver, with
	hal_stub.c in place of the Arduino HAL. With an argument, prints the
	time of each event, so that two versions can be compared. Exit status
	is 0 if all checks pass.

*/

#include "hal_stub.h"
#include "lmic.h"
#include "lmic_accessors.h"
#include "lmic_bandplan.h"

#include <stdio.h>
#include <string.h>

static int s_failures;
static int s_fTrace;

#define CHECK(cond) do {							\
	if (!(cond)) {								\
		++s_failures;							\
		printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);		\
	}									\
} while (0)

#define TICKS	((u4_t) LMIC_OSTICKS_PER_SEC)
#define HOUR	(3600u * TICKS)

static const u1_t kKey[16] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16 };
static const u1_t kHello[] = "Hello, world!";

static osjob_t s_radiojob;
static volatile int s_done;
static u4_t s_doneAt;
static volatile int s_txComplete;
static u4_t s_txStart;

static void trace(const char *pWhat) {
	if (s_fTrace)
		printf("%10lu %s txend=%ld\n", (unsigned long)(u4_t)os_getTime(), pWhat, (long)LMIC.txend);
}

static void radioDone(osjob_t *job) {
	LMIC_API_PARAMETER(job);
	s_done = 1;
	s_doneAt = (u4_t)os_getTime();
	trace("raw done");
}

static void onEvent_(void *pUserData, ev_t ev) {
	LMIC_UNREFERENCED_PARAMETER(pUserData);
	if (ev == EV_TXSTART) {
		s_txStart = (u4_t)os_getTime();
		trace("EV_TXSTART");
	}
	if (ev == EV_TXCOMPLETE) {
		s_txComplete = 1;
		trace("EV_TXCOMPLETE");
	}
}

static void sleepHours(unsigned h) {
	while (h-- != 0)
		hal_stub_advanceTicks(HOUR);
}

static void start(void) {
	hal_stub_startLmic();
	hal_stub_setRadioAutoComplete(1);
	LMIC_registerEventCb(onEvent_, NULL);
}

static void rawSetup(void) {
	LMIC_setFrequency(868100000);	// the simulated radio takes any
	LMIC_setRps(updr2rps(LORAWAN_DR3));
	LMIC_setRadioTxPower(10);
	LMIC_setNoRxIqInversion(1);
}

static void runRaw(u4_t maxTicks) {
	hal_stub_runUntilStop((u4_t)os_getTime() + maxTicks, &s_done);
	CHECK(s_done);
}

// start a transmit now; or, if delay is not zero, that many ticks from now.
static void rawTx(u4_t delay) {
	u4_t const t0 = (u4_t)os_getTime();

	LMIC_setRawTxData(kHello, sizeof kHello - 1);
	os_radio(RADIO_RST);
	s_radiojob.func = radioDone;
	s_done = 0;
	if (delay != 0) {
		LMIC.txend = (ostime_t)(t0 + delay);
		os_radio_v2(RADIO_TX_AT, &s_radiojob);
	} else {
		os_radio_v2(RADIO_TX, &s_radiojob);
	}
	runRaw(10 * TICKS);

	u4_t const airtime = (u4_t)calcAirTime(LMIC.rps, LMIC.dataLen);
	u4_t const spent = s_doneAt - t0;
	if (spent < delay + airtime || spent > delay + airtime + TICKS / 10) {
		++s_failures;
		printf("FAIL raw transmit: done after %.3f s, expected %.3f s\n",
			(double)spent / TICKS, (double)(delay + airtime) / TICKS);
	}
}

// one receive, at a time soon to come, that hears a frame.
static void rawRx(void) {
	static const u1_t frame[] = { 'p', 'i', 'n', 'g' };
	u4_t const t0 = (u4_t)os_getTime();
	const u1_t *pData;
	u1_t nData;

	hal_stub_setRxFrame(frame, sizeof frame, 0);
	LMIC_setNextRxTime((ostime_t)(t0 + TICKS / 10));
	LMIC.rxsyms = 8;
	os_radio(RADIO_RST);
	s_radiojob.func = radioDone;
	s_done = 0;
	os_radio_v2(RADIO_RX, &s_radiojob);
	runRaw(TICKS);
	CHECK(s_doneAt - t0 < TICKS);

	LMIC_getRawRxData(&pData, &nData);
	CHECK(nData == sizeof frame);
	CHECK(memcmp(pData, frame, sizeof frame) == 0);
}

// raw use only: no session, no join.
static void testRawOnly(unsigned hours) {
	start();
	rawSetup();
	sleepHours(hours);		// before the first use
	rawTx(0);
	rawRx();
	rawTx(TICKS / 2);
	sleepHours(hours);		// and between uses
	rawTx(0);
	rawRx();
	rawTx(TICKS / 2);
	CHECK(LMIC.opmode == OP_NONE);
	CHECK(os_queryNextJobTicks() == OS_NEXT_JOB_NEVER);
}

// send a LoRaWAN uplink; return the ticks to its start.
static u4_t uplink(void) {
	static u1_t data[1] = { 0x55 };
	u4_t const t0 = (u4_t)os_getTime();

	s_txComplete = 0;
	CHECK(LMIC_setTxData2(1, data, sizeof data, 0) == 0);
	for (int i = 0; ! s_txComplete && i < 48; ++i)
		hal_stub_runUntilStop((u4_t)os_getTime() + HOUR, &s_txComplete);
	CHECK(s_txComplete);
	return s_txStart - t0;
}

// raw use between LoRaWAN uplinks.
static void testMixed(unsigned hours) {
	start();
	LMIC_setSession(0x13, 0x26011234, (xref2u1_t)kKey, (xref2u1_t)kKey);
	LMIC_setLinkCheckMode(0);
	LMIC_setAdrMode(0);
	LMIC_setDrTxpow(LORAWAN_DR3, KEEP_TXPOW);
	uplink();

	// raw traffic must neither wait for the LoRaWAN times nor change them.
	ostime_t const avail = LMIC.globalDutyAvail;
	rawSetup();
	rawTx(0);
	rawRx();
	sleepHours(hours);
	rawTx(0);
	rawRx();
	rawTx(TICKS / 2);
	CHECK(LMIC.globalDutyAvail == avail);

	LMIC_setNoRxIqInversion(0);
	u4_t const wait = uplink();
	if (wait > 60 * TICKS) {
		++s_failures;
		printf("FAIL uplink after raw use and %u h idle: waited %.0f s\n",
			hours, (double)wait / TICKS);
	}

	// and the LoRaWAN duty cycle must hold after raw use.
	LMIC.globalDutyRate = 12;
	uplink();
	u4_t const t0 = s_txStart;
	u4_t const need = (u4_t)calcAirTime(updr2rps(LORAWAN_DR3), 14) << 12;
	rawSetup();
	rawTx(0);
	rawRx();
	LMIC_setNoRxIqInversion(0);
	uplink();
	CHECK(s_txStart - t0 + TICKS >= need);
}

int main(int argc, char **argv) {
	LMIC_UNREFERENCED_PARAMETER(argv);
	s_fTrace = argc > 1;

	for (unsigned h = 0; h <= 40; ++h) {
		testRawOnly(h);
		// the trace is for raw use alone; #1206 changes the uplinks.
		if (! s_fTrace)
			testMixed(h);
	}

	if (s_failures == 0)
		printf("test_raw: all passed\n");
	return s_failures == 0 ? 0 : 1;
}
