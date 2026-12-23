/*

Module:  test_compliance.c

Function:
	Host unit test for the compliance module's state machine: an echo
	request that arrives while an application uplink is pending is
	answered once the uplink is done.

Copyright and License:
	See LICENSE file accompanying this project.

Author:
	Terry Moore, MCCI Corporation	December 2026

Description:
	Runs against the real core, compiled for the region given to make,
	with hal_stub.c in place of the Arduino HAL. The test sets up an ABP
	session and hands the compliance module the messages a tester would
	send on port 224. Exit status is the number of failed checks.

*/

#include "hal_stub.h"
#include "lmic.h"
#include "lmic_compliance.h"
#include "lorawan_spec_compliance.h"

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

enum { DEVADDR = 0x26011234 };

static const u1_t kNwkSKey[16] = {
	0x2B, 0x7E, 0x15, 0x16, 0x28, 0xAE, 0xD2, 0xA6,
	0xAB, 0xF7, 0x15, 0x88, 0x09, 0xCF, 0x4F, 0x3C
};
static const u1_t kAppSKey[16] = {
	0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08,
	0x09, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x10
};

// uplinks started, by kind, and uplinks finished.
static volatile int s_nReport, s_nEcho, s_nApp, s_nTxComplete;
static volatile int s_stop;
static u1_t s_echo[8];
static unsigned s_nEchoBytes;

static void onEvent_(void *pUserData, ev_t ev) {
	LMIC_UNREFERENCED_PARAMETER(pUserData);
	if (ev == EV_TXSTART) {
		if (LMIC.pendTxPort != LORAWAN_PORT_COMPLIANCE) {
			++s_nApp;
		} else if (LMIC.pendTxLen == 2) {
			++s_nReport;
		} else {
			++s_nEcho;
			s_nEchoBytes = LMIC.pendTxLen < sizeof s_echo ? LMIC.pendTxLen : sizeof s_echo;
			memcpy(s_echo, LMIC.pendTxData, s_nEchoBytes);
		}
	}
	if (ev == EV_TXCOMPLETE) {
		++s_nTxComplete;
		s_stop = 1;
	}
}

static void runFor(u4_t ms) {
	hal_stub_runUntil((u4_t)os_getTime() + ms * (TICKS / 1000));
}

static void runUntilTxComplete(int nWant, u4_t secs) {
	u4_t const tEnd = (u4_t)os_getTime() + secs * TICKS;

	while (s_nTxComplete < nWant && (s4_t)(tEnd - (u4_t)os_getTime()) > 0) {
		s_stop = 0;
		hal_stub_runUntilStop(tEnd, &s_stop);
	}
}

static void testEchoWhileBusy(void) {
	static const u1_t activate[4] = { LORAWAN_COMPLIANCE_CMD_ACTIVATE, 1, 1, 1 };
	static const u1_t echo[4] = { LORAWAN_COMPLIANCE_CMD_ECHO, 1, 2, 3 };
	static const u1_t want[4] = { LORAWAN_COMPLIANCE_CMD_ECHO, 2, 3, 4 };
	static const u1_t data[1] = { 0x55 };

	printf("  echo request while an application uplink is pending\n");
	hal_stub_startLmic();
	hal_stub_setRadioAutoComplete(1);
	LMIC_registerEventCb(onEvent_, NULL);
	LMIC_setSession(0x13, DEVADDR, (xref2u1_t)kNwkSKey, (xref2u1_t)kAppSKey);
	LMIC_setLinkCheckMode(0);
	LMIC_setAdrMode(0);
#if CFG_as923
	LMIC_setDrTxpow(LORAWAN_DR2, KEEP_TXPOW);
#endif

	// test mode on: the first report follows about a second later.
	CHECK_EQ(LMIC_complianceRxMessage(LORAWAN_PORT_COMPLIANCE, activate, sizeof activate), LMIC_COMPLIANCE_RX_ACTION_START);
	runUntilTxComplete(1, 60);
	CHECK_EQ(s_nReport, 1);
	CHECK_EQ(s_nTxComplete, 1);

	// the module now waits 5 s. Half a second before the end, queue an
	// application uplink and hand over an echo request; the uplink is
	// still pending when the wait ends.
	runFor(4500);
	CHECK_EQ(LMIC_setTxData2(1, (xref2u1_t)data, sizeof data, 0), 0);
	CHECK_EQ(LMIC_complianceRxMessage(LORAWAN_PORT_COMPLIANCE, echo, sizeof echo), LMIC_COMPLIANCE_RX_ACTION_IGNORE);
	runFor(600);
	CHECK((LMIC.opmode & OP_TXDATA) != 0);
	CHECK_EQ(s_nApp, 1);

	// the echo goes out after the application uplink, before any report.
	runUntilTxComplete(3, 120);
	CHECK_EQ(s_nEcho, 1);
	CHECK_EQ(s_nReport, 1);
	CHECK_EQ(s_nEchoBytes, sizeof want);
	CHECK(memcmp(s_echo, want, sizeof want) == 0);

	// and reports go on afterwards.
	runUntilTxComplete(4, 120);
	CHECK_EQ(s_nReport, 2);
}

int main(void) {
	testEchoWhileBusy();

	if (s_failures == 0)
		printf("test_compliance: all passed\n");
	else
		printf("test_compliance: %d checks failed\n", s_failures);
	return s_failures;
}
