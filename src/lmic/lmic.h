/*
 * Copyright (c) 2014-2016 IBM Corporation.
 * Copyright (c) 2016 Matthijs Kooijman.
 * Copyright (c) 2016-2026 MCCI Corporation.
 * All rights reserved.
 *
 *  Redistribution and use in source and binary forms, with or without
 *  modification, are permitted provided that the following conditions are met:
 *  * Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 *  * Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *  * Neither the name of the <organization> nor the
 *    names of its contributors may be used to endorse or promote products
 *    derived from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL <COPYRIGHT HOLDER> BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

//! @file
//! @brief LMIC API

#ifndef _lmic_h_
#define _lmic_h_

#include "oslmic.h"
#include "lorabase.h"
// Join-Request retransmission back-off (lmic_join_backoff.c)
#include "lmic_join_backoff.h"
#ifndef _lmic_version_h_
# include "lmic_version.h"
#endif

#if LMIC_DEBUG_LEVEL > 0 || LMIC_X_DEBUG_LEVEL > 0
# if defined(LMIC_DEBUG_INCLUDE)
#   include LMIC_STRINGIFY(LMIC_DEBUG_INCLUDE)
# endif
#  ifdef LMIC_DEBUG_PRINTF_FN
     extern void LMIC_DEBUG_PRINTF_FN(const char *f, ...);
#  endif // ndef LMIC_DEBUG_PRINTF_FN
#endif

// if LMIC_DEBUG_PRINTF is now defined, just use it. This lets you do anything
// you like with a sufficiently crazy header file.
#if LMIC_DEBUG_LEVEL > 0
# ifndef LMIC_DEBUG_PRINTF
//  otherwise, check whether someone configured a print-function to be used,
//  and use it if so.
#   ifdef LMIC_DEBUG_PRINTF_FN
#     define LMIC_DEBUG_PRINTF(f, ...) LMIC_DEBUG_PRINTF_FN(f, ## __VA_ARGS__)
#     ifndef LMIC_DEBUG_INCLUDE // If you use LMIC_DEBUG_INCLUDE, put the declaration in there
        void LMIC_DEBUG_PRINTF_FN(const char *f, ...);
#     endif // ndef LMIC_DEBUG_INCLUDE
#   else // ndef LMIC_DEBUG_PRINTF_FN
//    if there's no other info, just use printf. In a pure Arduino environment,
//    that's what will happen.
#     include <stdio.h>
#     define LMIC_DEBUG_PRINTF(f, ...) printf(f, ## __VA_ARGS__)
#   endif // ndef LMIC_DEBUG_PRINTF_FN
# endif // ndef LMIC_DEBUG_PRINTF
# ifndef LMIC_DEBUG_FLUSH
#   ifdef LMIC_DEBUG_FLUSH_FN
#     define LMIC_DEBUG_FLUSH() LMIC_DEBUG_FLUSH_FN()
#   else // ndef LMIC_DEBUG_FLUSH_FN
//    if there's no other info, assume that flush is not needed.
#     define LMIC_DEBUG_FLUSH() do { ; } while (0)
#   endif // ndef LMIC_DEBUG_FLUSH_FN
# endif // ndef LMIC_DEBUG_FLUSH
#else // LMIC_DEBUG_LEVEL == 0
// If debug level is zero, printf and flush expand to nothing.
# define LMIC_DEBUG_PRINTF(f, ...)      do { ; } while (0)
# define LMIC_DEBUG_FLUSH()             do { ; } while (0)
#endif // LMIC_DEBUG_LEVEL == 0

//
// LMIC_X_DEBUG_LEVEL enables additional, special print functions for debugging
// RSSI features. This is used sparingly.
#if LMIC_X_DEBUG_LEVEL > 0
#  ifdef LMIC_DEBUG_PRINTF_FN
#    define LMIC_X_DEBUG_PRINTF(f, ...) LMIC_DEBUG_PRINTF_FN(f, ## __VA_ARGS__)
#  else
#    error "LMIC_DEBUG_PRINTF_FN must be defined for LMIC_X_DEBUG_LEVEL > 0."
#  endif
#else
#  define LMIC_X_DEBUG_PRINTF(f, ...)  do {;} while(0)
#endif

#ifdef __cplusplus
extern "C"{
#endif

//! Only For Antenna Tuning Tests !
//#define CFG_TxContinuousMode 1

// since this was announced as the API variable, we keep it. But it's not used,
// MAX_LEN_FRAME is what the code uses.
enum { MAX_FRAME_LEN      =  MAX_LEN_FRAME };   //!< Library cap on max frame length

enum { TXCONF_ATTEMPTS    =   8 };   //!< Transmit attempts for confirmed frames
enum { MAX_MISSED_BCNS    =  (2 * 60 * 60 + 127) / 128 };   //!< threshold for dropping out of class B, triggering rejoin requests
                                     // note that we need 100 ppm timing accuracy for
                                     // this, to keep the timing error to +/- 700ms.
enum { MAX_RXSYMS         = 350 };   // Stop tracking beacon if sync error grows beyond this. A 0.4% clock error
                                     // at SF9.125k means 512 ms; one symbol is 4.096 ms,
                                     // so this needs to be at least 125 for an STM32L0.
                                     // And for 100ppm clocks and 2 hours of beacon misses,
                                     // this needs to accommodate 1.4 seconds of error at
                                     // 4.096 ms/sym or at least 342 symbols.

// The defaults of LMIC.adrAckDelay (LINK_CHECK_DEAD) and LMIC.adrAckLimit
// (-LINK_CHECK_INIT); LMIC_setAdrAckLimits() changes them at run time.
enum { LINK_CHECK_CONT    =  0  ,    // continue with this after reported dead link
       LINK_CHECK_DEAD    =  32 ,    // after this UP frames and no response to ack from NWK assume link is dead (ADR_ACK_DELAY)
       LINK_CHECK_UNJOIN_MIN = LINK_CHECK_DEAD + 4,         // this is the minimum value of LINK_CHECK_UNJOIN if we parameterize
       LINK_CHECK_UNJOIN  =  LINK_CHECK_DEAD + (3 * 240),   // after this many UP frames and no response, switch to join (by default)
       LINK_CHECK_INIT    = -64 ,    // UP frame count until we ask for ack (ADR_ACK_LIMIT)
       LINK_CHECK_OFF     =-128 };   // link check disabled

enum { TIME_RESYNC        = 6*128 }; // secs
enum { TXRX_GUARD_ms      =  6000 };  // msecs - don't start TX-RX transaction before beacon
enum { JOIN_GUARD_ms      =  9000 };  // msecs - don't start Join Req/Acc transaction before beacon
enum { TXRX_BCNEXT_secs   =     2 };  // secs - earliest start after beacon time
enum { RETRY_PERIOD_secs  =     3 };  // secs - random period for retrying a confirmed send

#if CFG_LMIC_EU_like // EU868 spectrum ====================================================

enum { MAX_CHANNELS = 16 };      //!< Max supported channels
enum { MAX_BANDS    =  4 };

enum { LIMIT_CHANNELS = (1<<4) };   // EU868 will never have more channels
//! \internal
struct band_t {
    u2_t     txcap;     // duty cycle limitation: 1/txcap
    s1_t     txpow;     // maximum TX power
    u1_t     lastchnl;  // last used channel
    ostime_t avail;     // band is blocked until this time
};
TYPEDEF_xref2band_t; //!< \internal

struct lmic_saved_adr_state_s {
    u4_t        channelFreq[MAX_CHANNELS];
    u2_t        channelMap;
};

#elif CFG_LMIC_US_like  // US915 spectrum =================================================

struct lmic_saved_adr_state_s {
    u2_t        channelMap[(72+15)/16];  // enabled bits
    u2_t        activeChannels125khz;
    u2_t        activeChannels500khz;
};

#endif // ==========================================================================

typedef struct lmic_saved_adr_state_s   lmic_saved_adr_state_t;

// Keep in sync with evdefs.hpp::drChange
enum { DRCHG_SET, DRCHG_NOJACC, DRCHG_NOACK, DRCHG_NOADRACK, DRCHG_NWKCMD, DRCHG_FRAMESIZE };
enum { KEEP_TXPOW = -128 };


#if !defined(DISABLE_PING)
//! \internal
struct rxsched_t {
    dr_t     dr;
    u1_t     intvExp;   // 0..7
    u1_t     slot;      // runs from 0 to 128
    rxsyms_t rxsyms;
    ostime_t rxbase;
    ostime_t rxtime;    // start of next spot
    u4_t     freq;
};
TYPEDEF_xref2rxsched_t;  //!< \internal
#endif // !DISABLE_PING


#if !defined(DISABLE_BEACONS)
//! Parsing and tracking states of beacons.
enum { BCN_NONE    = 0x00,   //!< No beacon received
       BCN_PARTIAL = 0x01,   //!< Only first (common) part could be decoded (info,lat,lon invalid/previous)
       BCN_FULL    = 0x02,   //!< Full beacon decoded
       BCN_NODRIFT = 0x04,   //!< No drift value measured yet
       BCN_NODDIFF = 0x08 }; //!< No differential drift measured yet
//! Information about the last and previous beacons.
struct bcninfo_t {
    ostime_t txtime;  //!< Time when the beacon was sent
    u4_t     time;    //!< GPS time in seconds of last beacon (received or surrogate)
    s4_t     lat;     //!< Lat field of last beacon (valid only if BCN_FULL set)
    s4_t     lon;     //!< Lon field of last beacon (valid only if BCN_FULL set)
    s1_t     rssi;    //!< Adjusted RSSI value of last received beacon
    s1_t     snr;     //!< Scaled SNR value of last received beacon
    u1_t     flags;   //!< Last beacon reception and tracking states. See BCN_* values.
    //
    u1_t     info;    //!< Info field of last beacon (valid only if BCN_FULL set)
};
#endif // !DISABLE_BEACONS

/// \brief radio driver request codes
enum { RADIO_RST=0,     ///< reset, canceling any pending operations.
       RADIO_TX=1,      ///< transmit.
       RADIO_RX=2,      ///< receive single with time window
       RADIO_RXON=3,    ///< receive without time window
       RADIO_TX_AT=4,   ///< transmit at a specific time
       RADIO_RXON_C=5,  ///< open the class C window if possible.
       };

// Netid values /  lmic_t.netid
enum { NETID_NONE=(int)~0U, NETID_MASK=(int)0xFFFFFF };
// MAC operation modes (lmic_t.opmode).
enum { OP_NONE     = 0x0000,
       OP_SCAN     = 0x0001, //!< radio scan to find a beacon
       OP_TRACK    = 0x0002, //!< track my networks beacon (netid)
       OP_JOINING  = 0x0004, //!< device joining in progress (blocks other activities)
       OP_TXDATA   = 0x0008, //!< TX user data (buffered in pendTxData)
       OP_POLL     = 0x0010, //!< send empty UP frame to ACK confirmed DN/fetch more DN data
       OP_REJOIN   = 0x0020, //!< occasionally send JOIN REQUEST
       OP_SHUTDOWN = 0x0040, //!< prevent MAC from doing anything
       OP_TXRXPEND = 0x0080, //!< TX/RX transaction pending
       OP_RNDTX    = 0x0100, //!< prevent TX lining up after a beacon
       OP_PINGINI  = 0x0200, //!< pingable is initialized and scheduling active
       OP_PINGABLE = 0x0400, //!< we're pingable
       OP_NEXTCHNL = 0x0800, //!< find a new channel
       OP_LINKDEAD = 0x1000, //!< link was reported as dead
       OP_TESTMODE = 0x2000, //!< developer test mode
       OP_UNJOIN   = 0x4000, //!< unjoin and rejoin on next engineUpdate().
};
// TX-RX transaction flags - report back to user
enum { TXRX_ACK    = 0x80,   //!< confirmed UP frame was acked
       TXRX_NACK   = 0x40,   //!< confirmed UP frame was not acked
       TXRX_NOPORT = 0x20,   //!< set if a frame with a port was RXed, clr if no frame/no port
       TXRX_PORT   = 0x10,   //!< set if a frame with a port was RXed, LMIC.frame[LMIC.dataBeg-1] => port
       TXRX_LENERR = 0x08,   //!< set if frame was discarded due to length error.
       TXRX_PING   = 0x04,   //!< received in a scheduled RX slot or class C
       TXRX_DNW2   = 0x02,   //!< received in 2dn DN slot or class C
       TXRX_DNW1   = 0x01,   //!< received in 1st DN slot
};

///
/// \brief check whether flags say that message was a Class C downlink
///
static inline bit_t LMIC_txrxFlags_isClassC(u1_t flags) {
    return (flags & (TXRX_PING | TXRX_DNW2 | TXRX_DNW1)) == (TXRX_PING | TXRX_DNW2);
}

///
/// \brief check whether flags say that message was RX1 downlink
///
static inline bit_t LMIC_txrxFlags_isRx1(u1_t flags) {
    return (flags & (TXRX_PING | TXRX_DNW2 | TXRX_DNW1)) == (TXRX_DNW1);
}

///
/// \brief check whether flags say that message was RX2 downlink
///
static inline bit_t LMIC_txrxFlags_isRx2(u1_t flags) {
    return (flags & (TXRX_PING | TXRX_DNW2 | TXRX_DNW1)) == (TXRX_DNW2);
}

///
/// \brief check whether flags say that message was a Class A downlink
///
static inline bit_t LMIC_txrxFlags_isClassA(u1_t flags) {
    return LMIC_txrxFlags_isRx1(flags) || LMIC_txrxFlags_isRx2(flags);
}

///
/// \brief change txrx flag image to indicate Class C downlink
///
static inline u1_t LMIC_txrxFlags_setClassC(u1_t flags) {
    return (flags & ~TXRX_DNW1) | (TXRX_PING | TXRX_DNW2);
}

///
/// \brief change txrx flag image to indicate Class A RX1 downlink
///
static inline u1_t LMIC_txrxFlags_setRx1(u1_t flags) {
    return (flags & ~(TXRX_PING | TXRX_DNW2)) | (TXRX_DNW1);
}

///
/// \brief change txrx flag image to indicate Class A RX2 downlink
///
static inline u1_t LMIC_txrxFlags_setRx2(u1_t flags) {
    return (flags & ~(TXRX_PING | TXRX_DNW1)) | (TXRX_DNW2);
}

///
/// \brief change txrx flag image to indicate Class B Ping-slot downlink
///
static inline u1_t LMIC_txrxFlags_setRxPing(u1_t flags) {
    return (flags & ~(TXRX_DNW2 | TXRX_DNW1)) | (TXRX_PING);
}

/// \brief Event codes for event callback
enum _ev_t { EV_SCAN_TIMEOUT=1, EV_BEACON_FOUND,
             EV_BEACON_MISSED, EV_BEACON_TRACKED, EV_JOINING,
             EV_JOINED, EV_RFU1, EV_JOIN_FAILED, EV_REJOIN_FAILED,
             EV_TXCOMPLETE, EV_LOST_TSYNC, EV_RESET,
             EV_RXCOMPLETE, EV_LINK_DEAD, EV_LINK_ALIVE, EV_SCAN_FOUND,
             EV_TXSTART, EV_TXCANCELED, EV_RXSTART, EV_JOIN_TXCOMPLETE,
             EV_DEVNONCE_EXHAUSTED };
typedef enum _ev_t ev_t;

/// \brief Macro to initialize a normal table of event strings
#define LMIC_EVENT_NAME_TABLE__INIT                                         \
    "<<zero>>",                                                             \
    "EV_SCAN_TIMEOUT", "EV_BEACON_FOUND",                                   \
    "EV_BEACON_MISSED", "EV_BEACON_TRACKED", "EV_JOINING",                  \
    "EV_JOINED", "EV_RFU1", "EV_JOIN_FAILED", "EV_REJOIN_FAILED",           \
    "EV_TXCOMPLETE", "EV_LOST_TSYNC", "EV_RESET",                           \
    "EV_RXCOMPLETE", "EV_LINK_DEAD", "EV_LINK_ALIVE", "EV_SCAN_FOUND",      \
    "EV_TXSTART", "EV_TXCANCELED", "EV_RXSTART", "EV_JOIN_TXCOMPLETE",      \
    "EV_DEVNONCE_EXHAUSTED"

/// \brief Macro to initialize a compressed string of event strings
/// \details
/// iIf compiling for an AVR (or worried about it), you can use this multi-zero
/// string and put this in a single const F() string.  Index through this
/// counting up from 0, until you get to the entry you want or to an
// /entry that begins with a \0.
#define LMIC_EVENT_NAME_MULTISZ__INIT                                       \
    "<<zero>>\0"                                                            \
    "EV_SCAN_TIMEOUT\0" "EV_BEACON_FOUND\0"                                 \
    "EV_BEACON_MISSED\0" "EV_BEACON_TRACKED\0" "EV_JOINING\0"               \
    "EV_JOINED\0" "EV_RFU1\0" "EV_JOIN_FAILED\0" "EV_REJOIN_FAILED\0"       \
    "EV_TXCOMPLETE\0" "EV_LOST_TSYNC\0" "EV_RESET\0"                        \
    "EV_RXCOMPLETE\0" "EV_LINK_DEAD\0" "EV_LINK_ALIVE\0" "EV_SCAN_FOUND\0"  \
    "EV_TXSTART\0" "EV_TXCANCELED\0" "EV_RXSTART\0" "EV_JOIN_TXCOMPLETE\0"   \
    "EV_DEVNONCE_EXHAUSTED\0"

/// \brief LMIC error codes
enum lmic_tx_error_e {
    LMIC_ERROR_SUCCESS = 0,             ///< No error.
    LMIC_ERROR_TX_BUSY = -1,            ///< Transmit path was busy, mesage rejected.
    LMIC_ERROR_TX_TOO_LARGE = -2,       ///< Message was too long for configured LMIC buffers.
    LMIC_ERROR_TX_NOT_FEASIBLE = -3,    ///< Message was too long given region, spreading factor, and network settings.
    LMIC_ERROR_TX_FAILED = -4,          ///< Transmit failed for unspecified reason.
};

/// \brief LMIC result codes, as an integer type.
/// \sa lmic_tx_error_e
typedef int lmic_tx_error_t;

/// \brief Macro to initalize a normal table of error name strings
#define LMIC_ERROR_NAME__INIT                                               \
    "LMIC_ERROR_SUCCESS",                                                   \
    "LMIC_ERROR_TX_BUSY",                                                   \
    "LMIC_ERROR_TX_TOO_LARGE",                                              \
    "LMIC_ERROR_TX_NOT_FEASIBLE",                                           \
    "LMIC_ERROR_TX_FAILED"

/// \brief Macro to initialize a compressed string of error name strings
/// \details
/// If compling for an AVR (or worried about it), you can use this multi-zero
/// string and put this in a single const F() string.  Index through this
/// counting up from 0, until you get to the entry you want or to an
/// entry that begins with a \0.
/// \sa LMIC_ERROR_NAME__INIT
#define LMIC_ERROR_NAME_MULTISZ__INIT                                       \
    "LMIC_ERROR_SUCCESS\0"                                                  \
    "LMIC_ERROR_TX_BUSY\0"                                                  \
    "LMIC_ERROR_TX_TOO_LARGE\0"                                             \
    "LMIC_ERROR_TX_NOT_FEASIBLE\0"                                          \
    "LMIC_ERROR_TX_FAILED"

/// \brief Error codes returned for beacon operations.
enum lmic_beacon_error_e {
    LMIC_BEACON_ERROR_INVALID   = -2,       ///< Invalid beacon received.
    LMIC_BEACON_ERROR_WRONG_NETWORK = -1,   ///< Beacon received for wrong network.
    LMIC_BEACON_ERROR_SUCCESS_PARTIAL = 0,  ///< Partial success; first set of fields are OK.
    LMIC_BEACON_ERROR_SUCCESS_FULL = 1,     ///< Full beacon successfuly received.
};

/// \brief Error codes returned for beacon operations.
/// \sa lmic_beacon_error_e
typedef s1_t lmic_beacon_error_t;

/// \brief return \c true if beacon error code indicates a sucessful beacon.
static inline bit_t LMIC_BEACON_SUCCESSFUL(lmic_beacon_error_t e) {
    return e < 0;
}

enum {
        //! \brief This value represents 100% error in LMIC.clockError
        MAX_CLOCK_ERROR = 65536,
        //! \brief maximum clock error that users can specify: 4000 ppm (0.4%).
        //! \details This is the limit for clock error, unless LMIC_ENABLE_arbitrary_clock_error is set.
        //! The default is 4,000 ppm, which is .004, or 0.4%; this is what you get on an
        //! STM32L0 running with the HSI oscillator after cal. If your clock error is bigger,
        //! usually you want to calibrate it so that millis() and micros() are reasonably
        //! accurate. Important: do not use clock error to compensate for late serving
        //! of the LMIC. If you see that LMIC.radio.rxlate_count is increasing, you need
        //! to adjust your application logic so the LMIC gets serviced promptly when a
        //! Class A downlink (or beacon) is pending.
        LMIC_kMaxClockError_ppm = 4000,
};

// callbacks for client alerts.
// types and functions are always defined, to reduce #ifs in example code and libraries.
typedef void LMIC_ABI_STD lmic_rxmessage_cb_t(void *pUserData, uint8_t port, const uint8_t *pMessage, size_t nMessage);
typedef void LMIC_ABI_STD lmic_txmessage_cb_t(void *pUserData, int fSuccess);
typedef void LMIC_ABI_STD lmic_event_cb_t(void *pUserData, ev_t e);

///
/// \brief network time request callback function type
///
/// \param pUserData [in]   value passed to corresponding network time request.
/// \param flagSuccess [in] \c true if a network time was received, otherwise \c false.
///
/// A function of this type is called when a time-request succeeds or when we get a
/// downlink without time request, "completing" the pending time request.
///
/// \note This function is defined unconditionally (even if network time support is
///     not enabled), because we don't want APIs and types to change based on config.
///
typedef void LMIC_ABI_STD lmic_request_network_time_cb_t(void *pUserData, int flagSuccess);

///
/// \brief link check request callback function type
///
/// \param pUserData [in]   value passed to the corresponding link check request.
/// \param flagSuccess [in] \c true if a LinkCheckAns was received, otherwise \c false.
/// \param margin [in]      the link margin in dB reported by the network (valid only on success).
/// \param gwCnt [in]       the number of gateways that received the uplink (valid only on success).
///
/// A function of this type is called when a link check request succeeds, or when
/// the uplink carrying the request completes without a LinkCheckAns.
///
/// \note This type is defined unconditionally (even if link check support is
///     not enabled), because we don't want APIs and types to change based on config.
///
typedef void LMIC_ABI_STD lmic_request_link_check_cb_t(void *pUserData, int flagSuccess, u1_t margin, u1_t gwCnt);

/// \brief how the network represents time.
typedef u4_t lmic_gpstime_t;

// rather than deal with 1/256 second tick, we adjust ostime back
// (as it's high res) to match tNetwork.
typedef struct lmic_time_reference_s lmic_time_reference_t;

struct lmic_time_reference_s {
    /// our best idea of when we sent the uplink (end of packet).
    ostime_t tLocal;
    /// the network's best idea of when we sent the uplink.
    lmic_gpstime_t tNetwork;
};

enum lmic_request_time_state_e {
    lmic_RequestTimeState_idle = 0,     ///< we're not doing anything
    lmic_RequestTimeState_tx,           ///< we want to tx a time request on next uplink
    lmic_RequestTimeState_rx,           ///< we have tx'ed, next downlink completes.
    lmic_RequestTimeState_success       ///< we sucessfully got time.
};

typedef u1_t lmic_request_time_state_t;

enum lmic_engine_update_state_e {
    lmic_EngineUpdateState_idle = 0,    ///< engineUpdate is idle.
    lmic_EngineUpdateState_busy = 1,    ///< engineUpdate is busy, but has not been reentered.
    lmic_EngineUpdateState_again = 2,   ///< engineUpdate is busy, and has to be evaluated again.
};

typedef u1_t lmic_engine_update_state_t;

///
/// \brief abstract type for collection of client data that survives LMIC_reset().
///
/// \details
///     There are a variety of client registration linkage items that
///     must live through LMIC_reset(), because LMIC_reset() is called
///     at frame-rollover time.  We group them together into a structure
///     to make copies easy.
///
/// \sa lmic_client_data_s
///
typedef struct lmic_client_data_s lmic_client_data_t;

//! contents of lmic_client_data_t
struct lmic_client_data_s {

    /* pointer-width things come first */
#if LMIC_ENABLE_DeviceTimeReq
    lmic_request_network_time_cb_t *pNetworkTimeCb; //!< call-back routine for network time
    void        *pNetworkTimeUserData;              //!< call-back data for network time.
#endif
#if LMIC_ENABLE_LinkCheckReq
    lmic_request_link_check_cb_t *pLinkCheckCb;     //!< call-back routine for link check
    void        *pLinkCheckUserData;                //!< call-back data for link check.
#endif

#if LMIC_ENABLE_user_events
    lmic_event_cb_t     *eventCb;           //!< user-supplied callback function for events.
    void                *eventUserData;     //!< data for eventCb
    lmic_rxmessage_cb_t *rxMessageCb;       //!< user-supplied message-received callback
    void                *rxMessageUserData; //!< data for rxMessageCb
    lmic_txmessage_cb_t *txMessageCb;       //!< transmit-complete message handler; reset on each tx complete.
    void                *txMessageUserData; //!< data for txMessageCb.
#endif // LMIC_ENABLE_user_events

    /* next we have things that are (u)int32_t */
    /* none at the moment */

    /* next we have things that are (u)int16_t */

    u2_t        clockError;                 //!< Inaccuracy in the clock. CLOCK_ERROR_MAX represents +/-100% error

    /* finally, things that are (u)int8_t */
    u1_t        devStatusAns_battery;       //!< value to report in MCMD_DevStatusAns message.
};

/****************************************************************************\
|
|   Radio driver interface
|
\****************************************************************************/

///
/// \brief concrete type for holding the radio state mask.
///
/// Must be wide enough to hold values of type lmic_radio_state_e.
///
/// \sa lmic_radio_state_e
///
typedef u1_t lmic_radio_state_t;

///
/// \brief radio driver state mask
///
enum lmic_radio_state_e {
    LMIC_RADIO_EV_NONE      = 0u,           ///< no events reported
    LMIC_RADIO_EV_TXSTART   = (1u << 0),    ///< transmit started
    LMIC_RADIO_EV_TXDONE    = (1u << 1),    ///< transmit complete, TXSTART will still
                                            ///  be set
    LMIC_RADIO_EV_TXDEFER   = (1u << 2),    ///< transmit deferred (LBT)
    LMIC_RADIO_EV_TXUNKNOWN = (1u << 3),    ///< transmit unknown event.
    LMIC_RADIO_EV_RXSTART   = (1u << 4),    ///< receive started
    LMIC_RADIO_EV_RXDONE    = (1u << 5),    ///< rx complete
    LMIC_RADIO_EV_RXTIMEOUT = (1u << 6),    ///< rx timed out; RXDONE also set.
    LMIC_RADIO_EV_RXUNKNOWN = (1u << 7),    ///< rx timed out, not sure whay.
};

///
/// \brief container type for radio driver state mask
/// \sa lmic_radio_state_e
///
typedef u1_t lmic_radio_state_t;

///
/// \brief radio request flags
///
enum lmic_radio_flags_e {
    LMIC_RADIO_FLAGS_NO_RX_IQ_INVERSION     = 1u << 0,  ///< if set, don't invert IQ on receive
};

///
/// \brief container type for radio request flags
/// \sa lmic_radio_flags_e
///
typedef u1_t lmic_radio_flags_t;


///
/// \brief  Instance data for LMIC radio driver
///
/// \details
///     Eventually this will be used for all portable things for the radio driver,
///     but for now it's where we can start to add things.
///
typedef struct lmic_radio_data_s lmic_radio_data_t;

///
/// \brief  Details of instance data for LMIC radio driver
///
struct lmic_radio_data_s {
    /// frequency for this radio operation
    u4_t        freq;
    /// pointer to buffer
    u1_t        *pFrame;
    /// input: rxwindow open time; output: time of receipt of last bit.
    ostime_t    rxtime;

    /// radio parameter settings for this radio operation. (two bytes)
    rps_t       rps;
    /// timeout in symbols (2 bytes)
    rxsyms_t    rxsyms;

    /// size of buffer (in for TX, out for RX; RX assumes actual size is
    /// MAX_LEN_FRAME)
    u1_t        dataLen;

    /// various flags
    lmic_radio_flags_t flags;

    /// the radio driver's copy of txpow, in dB limited by adrTxPow, and
    /// also adjusted for EIRP/antenna gain considerations.
    /// This is just the radio's idea of power. So if you are
    /// controlling EIRP, and you have 3 dB antenna gain, this
    /// needs to reduced by 3 dB.
    s1_t        txpow;

    /// radio state mask; used by radio driver.
    lmic_radio_state_t state;

    /// job to be scheduled when radio operation completes.
    osjob_t     *pRadioDoneJob;

    /// Total os ticks of accumulated delay error. Can overflow!
    ostime_t    rxlate_ticks;
    /// Total os ticks of accumulated tx delay error. Can overflow!
    ostime_t    txlate_ticks;
    /// Count of rx late launches.
    u2_t        rxlate_count;
    /// Count of tx late launches.
    u2_t        txlate_count;
};


/****************************************************************************\
|
|   Class C definitions
|
\****************************************************************************/

/// \ingroup ClassC
///     @{

///
/// \brief  internal state flacs for class C operation
///
/// \sa lmic_class_c_flags_u
///
typedef union lmic_class_c_flags_u lmic_class_c_flags_t;

///
/// \brief details of lmic_class_c_flags_t.
///
/// \details
///     Two views are provided: the \c mask field, which
///     can be used for mass initialization; and the various
///     bits in the \c f field, which are used for normal
///     computations.
///
union lmic_class_c_flags_u {
    unsigned    mask;   ///< view all the flags as a word so we can reset them easily.

    /// \brief the Class C operating flags
    struct lmic_class_c_flags_s {
        unsigned    fEnabled: 1;    ///< true if class C operation is enabled.
        unsigned    fRx2Active: 1;  ///< true if we think that RX2 is active.
    } f;                ///< access the class C flags individually.
};

///
/// \brief requests from outside the LMIC to inside the LMIC, for class C
///
/// \details
///     Enabling and disabling Class C operation can happen from outside the LMIC,
///     or as the result of processing a callback. It's very fragile to require
///     users to understand the LMIC state, so (at least for Class C), we provide
///     APIs that are safe to call at any time. The tradeoff is that the operation
///     is asynchronous -- it doesn't complete until the LMIC gets scheduled.
///     An object of this type is used to represent these requests.
///
/// \sa lmic_class_c_requests_u
///
typedef union lmic_class_c_requests_u lmic_class_c_requests_t;

///
/// \brief details of lmic_class_c_requests_t
///
/// \details
///     Two views are provided: the \c mask field, which
///     can be used for mass initialization; and the various
///     bits in the \c f field, which are used for normal
///     computations.
///
/// \sa lmic_class_c_requests_t
///
union lmic_class_c_requests_u {
    unsigned    mask;   ///< view all the flags as a word so we can reset them easily.

    /// \brief the Class C request flags
    struct lmic_class_c_requests_s {
        unsigned    fPending:       1;  ///< true while API job is pending.
        unsigned    fStateChangeRq: 1;  ///< true if the outside world has asked for
                                        ///  a change in state; target state will be
                                        ///  the desired state.
        unsigned    fTargetState: 1;    ///< true if enable requested; false otherwise.
    } f;    ///< access the Class C request flags individually.
};

///
/// \brief the structure containing class C state
///
/// \details
///     State for class C operations are incapsulated in a single object,
///     so that conditional compiles are easier to read.
///
/// \sa lmic_class_c_s
///
typedef struct lmic_class_c_s lmic_class_c_t;

///
/// \brief details of class C state
///
/// \sa lmic_class_c_t
///
struct lmic_class_c_s {
    osjob_t                 job;        ///< the job for API requests
    osjob_t                 rxJob;      ///< the radio's completion job for the class C receive
    lmic_class_c_flags_t    flags;      ///< the state flags
    lmic_class_c_requests_t requests;   ///< the request flags
    u1_t                    frame[MAX_LEN_FRAME];
};

///     @}

/****************************************************************************\
|
|   The LMIC instance object
|
\****************************************************************************/

/// \brief Instance data for the LMIC.
struct lmic_t {
    /// client setup data, survives LMIC_reset().
    lmic_client_data_t  client;

    /// Join-Requests sent since devNonceStart; at 0x10000 every DevNonce
    /// has been used once and the LMIC sends no more. Survives LMIC_reset().
    u4_t        devNonceCount;
    /// DevNonce for the next Join-Request: (devNonceStart + devNonceCount)
    /// modulo 0x10000. Survives LMIC_reset().
    u2_t        devNonce;
    /// first DevNonce of the current sequence: chosen at random by the
    /// first LMIC_reset() after power-up, unless set or restored.
    u2_t        devNonceStart;
    /// nonzero once the sequence has been chosen, set or restored.
    u1_t        devNonceSet;

    /// Join-Request retransmission back-off (lmic_join_backoff.c).
    /// LMIC_reset() clears this member and everything after it; saved in
    /// the session state blob.
    lmic_join_backoff_state_t joinBackoff;

    /// the OS job object. pointer alignment. This is only for use by the LMIC for
    /// running the state machine. Don't use it for other purposes.
    osjob_t     osjob;

    /// the OS job object for events. pointer alignment. This is only for use by
    /// the LMIC for injecting deferred callbacks. Don't use it for other purposes.
    osjob_t     osjob_defer;

#if !defined(DISABLE_BEACONS)
    bcninfo_t   bcninfo;      ///< Last received beacon info
#endif

#if !defined(DISABLE_PING)
    rxsched_t   ping;         ///< Data for handling ping scheduling.
#endif

    /// the radio driver portable context
    lmic_radio_data_t   radio;

    /* (u)int32_t things */

    // Radio settings TX/RX (also accessed by HAL)
    ostime_t    txend;      ///< time of end of last transmit
    ostime_t    rxtime;     ///< time of end of last receive
    ostime_t    nextRxTime; ///< time of start of next receive

    // LBT info
    ostime_t    lbt_ticks;      ///< ticks to listen for interference before transmitting.

    u4_t        freq;           ///< most recent frequency, Hz.

    ostime_t    globalDutyAvail; ///< time when device can send again
    ostime_t    syncTime;       ///< last call of LMICcore_syncTimes(); every wait is counted from here or later.

    u4_t        netid;        ///< current network id (~0 - none)
    devaddr_t   devaddr;      ///< current device address. Zero means not joined.
    u4_t        seqnoDn;      ///< FCntDown (downlink seqno)
    u4_t        seqnoUp;      ///< FCntUp (uplink seqno)
    u4_t        dn2Freq;      ///< the frequency to use for RX2.

#if !defined(DISABLE_BEACONS)
    ostime_t    bcnRxtime;
#endif

#if LMIC_ENABLE_DeviceTimeReq
    // put here for alignment, to reduce RAM use.
    ostime_t    localDeviceTime;    // the LMIC.txend value for last DeviceTimeAns
    lmic_gpstime_t netDeviceTime;   // the netDeviceTime for lastDeviceTimeAns
                                    // zero ==> not valid.
#endif // LMIC_ENABLE_DeviceTimeReq

    // Channel scheduling -- very much private
#if CFG_LMIC_EU_like
    band_t      bands[MAX_BANDS];
    u4_t        channelFreq[MAX_CHANNELS];
#if !defined(DISABLE_MCMD_DlChannelReq)
    u4_t        channelDlFreq[MAX_CHANNELS];
#endif
    // bit map of enabled datarates for each channel
    u2_t        channelDrMap[MAX_CHANNELS];
    u2_t        channelMap;
    u2_t        channelShuffleMap;
#elif CFG_LMIC_US_like
    u2_t        channelMap[(72+15)/16];  // enabled bits
    u2_t        channelShuffleMap[(72+15)/16];  // enabled bits
    u2_t        activeChannels125khz;
    u2_t        activeChannels500khz;
#endif

    /* (u)int16_t things */
    rps_t       rps;            // radio parameter selections: SF, BW, CodingRate, NoCrc, implicit hdr
    u2_t        opmode;         // engineUpdate() operating mode flags

    s2_t        adrAckReq;      // counter for link integrity tracking (LINK_CHECK_OFF=off)
    u1_t        adrAckLimit;    // ADR_ACK_LIMIT: uplinks without a downlink before ADRACKReq
    u1_t        adrAckDelay;    // ADR_ACK_DELAY: uplinks after that before the link is dead

#if !defined(DISABLE_BEACONS)
    s2_t        drift;          // last measured drift
    s2_t        lastDriftDiff;
    s2_t        maxDriftDiff;
    rxsyms_t    bcnRxsyms;      //
#endif

    /* (u)int8_t things */
    lmic_engine_update_state_t engineUpdateState;   // state of the engineUpdate() evaluator.
    s1_t        rssi;
    s1_t        snr;            // LMIC.snr is SNR times 4
    rxsyms_t    rxsyms;         // symbols for receive timeout.
    u1_t        dndr;
    s1_t        txpow;          // transmit dBm (administrative)
    s1_t        lbt_dbmax;      // max permissible dB on our channel (eg -80)

    u1_t        txChnl;          // channel for next TX
    u1_t        globalDutyRate;  // max rate: 1/2^k
#if CFG_LMIC_US_like
    u1_t        txChnl_125kHz;  ///< during joins on 500 kHz, the 125 kHz channel
                                ///  that was last used.
#endif
    u1_t        upRepeat;     // configured up repeat
    s1_t        adrTxPow;     // ADR adjusted TX power
    u1_t        datarate;     // current data rate
    u1_t        errcr;        // error coding rate (used for TX only)
    u1_t        rejoinCnt;    // adjustment for rejoin datarate

    u1_t        upRepeatCount;  // current up-repeat
    bit_t       initBandplanAfterReset; // cleared by LMIC_reset(), set by first join. See issue #244

    u1_t        pendTxPort;
    u1_t        pendTxConf;   // confirmed data
    u1_t        pendTxLen;    // count of bytes in pendTxData.
    u1_t        pendTxData[MAX_LEN_PAYLOAD];

    u1_t        pendMacLen;         // number of bytes of pending Mac response data
    bit_t       pendMacPiggyback;   // received on port 0 or piggyback?
    // response data if piggybacked
    u1_t        pendMacData[LWAN_FCtrl_FOptsLen_MAX];

    u1_t        nwkKey[16];   // network session key
    u1_t        artKey[16];   // application router session key

    u1_t        dnConf;       // dn frame confirm pending: LORA::FCT_ACK or 0
    u1_t        lastDnConf;   // downlink with seqnoDn-1 requested confirmation
    u1_t        adrChanged;

    u1_t        rxDelay;      // Rx delay after TX

    u1_t        margin;
    s1_t        devAnsMargin; // SNR value between -32 and 31 (inclusive) for the last successfully received DevStatusReq command
    u1_t        adrEnabled;
    u1_t        moreData;     // NWK has more data pending
#if LMIC_ENABLE_TxParamSetupReq
    u1_t        txParam;        // the saved TX param byte.
#endif
#if LMIC_ENABLE_DeviceTimeReq
    lmic_request_time_state_t txDeviceTimeReqState;  // current state, initially idle.
    u1_t        netDeviceTimeFrac;     // updated on any DeviceTimeAns.
#endif
#if LMIC_ENABLE_LinkCheckReq
    lmic_request_time_state_t txLinkCheckReqState;  // current state, initially idle; uses the time-request states.
    u1_t        linkCheckMargin;       // margin from the last LinkCheckAns.
    u1_t        linkCheckGwCnt;        // gateway count from the last LinkCheckAns.
#endif

    // rx1DrOffset is the offset from uplink to downlink datarate
    u1_t        rx1DrOffset;  // captured from join. zero by default.

    // 2nd RX window (after up stream)
    u1_t        dn2Dr;
#if !defined(DISABLE_MCMD_RXParamSetupReq)
    u1_t        dn2Ans;       // 0=no answer pend, 0x80+ACKs
#endif
#if !defined(DISABLE_MCMD_DlChannelReq)
    u1_t        macDlChannelAns;        // 0 ==> no answer pending, 0x80+ACK bits
#endif
#if !defined(DISABLE_MCMD_RXTimingSetupReq)
    bit_t       macRxTimingSetupAns;    // 0 ==> no answer pend, non-zero inserts response.
#endif

    // Class B state
#if !defined(DISABLE_BEACONS)
    u1_t        missedBcns;   // unable to track last N beacons
    u1_t        bcninfoTries; // how often to try (scan mode only)
#endif
    // Public part of MAC state
    u1_t        txCnt;
    /// 1: the uplink in progress is a MAC-only frame sent ahead of the
    /// pending application payload; 2: that frame is done, and the next
    /// uplink carries the payload. 0 otherwise.
    u1_t        txMacOnly;
    u2_t        txrxFlags;  ///< transaction flags (TX-RX combo)

    u1_t        dataBeg;    // 0 or start of data (dataBeg-1 is port)
    u1_t        dataLen;    // 0 no data or zero length data, >0 byte count of data
    u1_t        frame[MAX_LEN_FRAME];

#if !defined(DISABLE_BEACONS)
    u1_t        bcnChnl;
#endif

    u1_t        noRXIQinversion;
    u1_t        saveIrqFlags;   // last LoRa IRQ flags

    // Class C state
#if LMIC_ENABLE_class_c
    lmic_class_c_t  classC;     ///< the state for class C.
#endif
};

//! \var struct lmic_t LMIC
//! The state of LMIC MAC layer is encapsulated in this variable.
DECLARE_LMIC; //!< \internal

/****************************************************************************\
|
|   API functions
|
\****************************************************************************/

//! Construct a bit map of allowed datarates from drlo to drhi (both included).
#define DR_RANGE_MAP(drlo,drhi) (((u2_t)0xFFFF<<(drlo)) & ((u2_t)0xFFFF>>(15-(drhi))))
/// \brief set the duty-cycle limit and maximum power of a channel group (configurable-channel regions).
///
/// A channel group is the set of channels that share one regulatory
/// duty-cycle limit and power limit; a channel belongs to a group by its
/// frequency.
///
/// \param group	channel group index, 0..MAX_BANDS-1.
/// \param txpow	maximum transmit power for the group, dBm.
/// \param txcap	duty-cycle divisor: the group may be used 1/txcap of the time.
///
/// \return non-zero if \p group names a group in this region. Fixed-channel
///	regions have no groups and return non-zero without doing anything.
bit_t LMIC_setupChannelGroup (u1_t group, s1_t txpow, u2_t txcap);

/// \brief deprecated name for LMIC_setupChannelGroup().
static inline bit_t LMIC_setupBand (u1_t bandidx, s1_t txpow, u2_t txcap) LMIC_DEPRECATED("use LMIC_setupChannelGroup()");
static inline bit_t LMIC_setupBand (u1_t bandidx, s1_t txpow, u2_t txcap) {
	return LMIC_setupChannelGroup(bandidx, txpow, txcap);
}

/// \brief define or redefine a channel (configurable-channel regions).
///
/// \param channel	channel index, from LMIC_queryNumDefaultChannels() to MAX_CHANNELS-1.
///			Default channels cannot be changed.
/// \param freq		uplink frequency in Hz; zero disables the channel.
/// \param drmap	bit i set if data rate i is allowed; zero means the region default.
/// \param group	channel group index, or -1 to choose the group from the frequency.
///
/// \return non-zero if the channel was set. Fixed-channel regions return zero.
bit_t LMIC_setupChannel (u1_t channel, u4_t freq, u2_t drmap, s1_t group);

/// \brief disable a channel.
///
/// \return non-zero if \p channel was valid (and, in fixed-channel regions,
///	was enabled before the call).
bit_t LMIC_disableChannel (u1_t channel);

/// \brief enable a channel.
///
/// \return non-zero if \p channel was valid (and, in fixed-channel regions,
///	was disabled before the call).
bit_t LMIC_enableChannel(u1_t channel);

/// \brief enable the eight 125 kHz channels and one 500 kHz channel of a sub-band (fixed-channel regions).
bit_t LMIC_enableSubBand(u1_t band);

/// \brief disable the eight 125 kHz channels and one 500 kHz channel of a sub-band (fixed-channel regions).
bit_t LMIC_disableSubBand(u1_t band);

/// \brief enable one sub-band and disable all others (fixed-channel regions).
bit_t LMIC_selectSubBand(u1_t band);

//! \brief get the number of (fixed) default channels before the programmable channels.
u1_t  LMIC_queryNumDefaultChannels(void);

/// \brief the bandwidth of a channel, as reported by LMIC_queryChannel().
typedef enum lmic_channel_bandwidth_e {
	LMIC_CHANNEL_BW_125kHz = 0,
	LMIC_CHANNEL_BW_250kHz,
	LMIC_CHANNEL_BW_500kHz,
	LMIC_CHANNEL_BW_BY_DATARATE,	///< varies with the data rate; see \c drMap and the region's DR table
} lmic_channel_bandwidth_t;

enum { LMIC_CHANNEL_NO_GROUP = 0xFF };	///< \c group value when the region has no channel groups

/// \brief description of one channel, filled in by LMIC_queryChannel().
typedef struct lmic_channel_info_s {
	u4_t	uplinkFreq;	///< uplink frequency, Hz; zero if the channel is not defined.
	u4_t	downlinkFreq;	///< RX1 downlink frequency, Hz.
	u2_t	drMap;		///< bit i set if data rate i may be used on this channel.
	u1_t	group;		///< channel group index (duty-cycle class), or \c LMIC_CHANNEL_NO_GROUP.
	u1_t	bandwidth;	///< a \c lmic_channel_bandwidth_t value.
	bit_t	enabled;	///< non-zero if the channel is enabled.
	bit_t	isDefault;	///< non-zero if the channel is fixed by the region and cannot be changed.
} lmic_channel_info_t;

/// \brief return the number of channel indices in the active region (16, 72 or 96).
u1_t  LMIC_queryChannelCount(void);

/// \brief describe a channel.
///
/// \param channel	channel index, 0..LMIC_queryChannelCount()-1.
/// \param pInfo	receives the description.
///
/// \return non-zero if \p channel is a valid index for the active region;
///	zero otherwise, and \p *pInfo is not changed.
bit_t LMIC_queryChannel(u1_t channel, lmic_channel_info_t *pInfo);

//! \brief check whether the LMIC is ready for a transmit packet
bit_t LMIC_queryTxReady(void);

/// \brief find a data rate that can carry a frame.
///
/// Starting at \p dr, step to faster data rates until one has a maximum
/// frame length that holds a data frame with \p payloadSize bytes of
/// payload (header, FPort and MIC, but no FOpts). The search stops at the
/// first data rate the region doesn't allow. LMIC_sendWithCallback() uses
/// this to raise the data rate when a frame doesn't fit; an application
/// can call it first, to split the message instead.
///
/// \param dr		the data rate to start from, normally LMIC.datarate.
/// \param payloadSize	the number of bytes of application payload.
///
/// \return the data rate found; \p dr if none fits, or if \p payloadSize
///	is larger than MAX_LEN_PAYLOAD.
dr_t  LMIC_feasibleDataRateForFrame(dr_t dr, u1_t payloadSize);

void  LMIC_setDrTxpow   (dr_t dr, s1_t txpow);  // set default/start DR/txpow
void  LMIC_setAdrMode   (bit_t enabled);        // set ADR mode (if mobile turn off)

#if !defined(DISABLE_JOIN)
bit_t LMIC_startJoining (void);
void  LMIC_tryRejoin    (void);
void  LMIC_unjoin       (void);
/// \brief stop a join in progress, between Join-Requests.
///
/// The join back-off and the DevNonce sequence are kept; a later
/// LMIC_startJoining() continues them (the back-off keeps its T0, and the
/// next Join-Request uses the next DevNonce). Returns 0, and changes
/// nothing, while a Join-Request is on the air or its receive windows are
/// open (OP_TXRXPEND): call it again after EV_JOIN_TXCOMPLETE. Returns 1
/// otherwise, also when no join is running.
///
/// Unlike LMIC_unjoin(), this ends the join loop; unlike LMIC_reset(), it
/// keeps the back-off and the channel plan. While not joined, anything
/// that runs the MAC engine (for example LMIC_setTxData2()) starts a new
/// join.
bit_t LMIC_stopJoining  (void);
void  LMIC_unjoinAndRejoin (void);
#endif

void  LMIC_shutdown     (void);
void  LMIC_init         (void);
void  LMIC_reset        (void);
void  LMIC_clrTxData    (void);
void  LMIC_setTxData    (void);
void  LMIC_setTxData_strict(void);
lmic_tx_error_t LMIC_setTxData2(u1_t port, xref2u1_t data, u1_t dlen, u1_t confirmed);
lmic_tx_error_t LMIC_setTxData2_strict(u1_t port, xref2u1_t data, u1_t dlen, u1_t confirmed);
lmic_tx_error_t LMIC_sendWithCallback(u1_t port, xref2u1_t data, u1_t dlen, u1_t confirmed, lmic_txmessage_cb_t *pCb, void *pUserData);
lmic_tx_error_t LMIC_sendWithCallback_strict(u1_t port, xref2u1_t data, u1_t dlen, u1_t confirmed, lmic_txmessage_cb_t *pCb, void *pUserData);
void  LMIC_sendAlive    (void);

#if !defined(DISABLE_BEACONS)
bit_t LMIC_enableTracking  (u1_t tryBcnInfo);
void  LMIC_disableTracking (void);
#endif

#if !defined(DISABLE_PING)
void  LMIC_stopPingable  (void);
void  LMIC_setPingable   (u1_t intvExp);
#endif

void LMIC_setSession (u4_t netid, devaddr_t devaddr, xref2u1_t nwkKey, xref2u1_t artKey);
/// \brief DevNonce the next Join-Request will use, 0 to 0xFFFF.
u4_t LMIC_getNextDevNonce (void);
/// \brief start a new DevNonce sequence at \p next (0 to 0xFFFF): the
///	count of Join-Requests goes to 0, which also clears the stop after
///	every DevNonce has been used (EV_DEVNONCE_EXHAUSTED). Returns 0 and
///	changes nothing if \p next is out of range.
bit_t LMIC_setNextDevNonce (u4_t next);
/// \brief forget the join history after a provisioning change.
///
/// Clears the join back-off (as LMIC_clearJoinBackoff() does) and starts
/// a new DevNonce sequence at a random value with a count of 0, which also
/// clears the stop after every DevNonce has been used. It does not touch
/// the session (DevAddr, keys, frame counters) and works whether or not
/// the LMIC is joined; the caller decides whether to unjoin. Call it when
/// DevEUI, JoinEUI or AppKey changes, then save the session state
/// (LMIC_saveSessionState()), so the saved join state is cleared too.
void LMIC_clearJoinState (void);
void LMIC_setLinkCheckMode (bit_t enabled);
bit_t LMIC_setAdrAckLimits (u1_t limit, u1_t delay);
void LMIC_getAdrAckLimits (u1_t *pLimit, u1_t *pDelay);
void LMIC_setClockError(u2_t error);

u4_t LMIC_getSeqnoUp    (void);
u4_t LMIC_setSeqnoUp    (u4_t);
void LMIC_getSessionKeys (u4_t *netid, devaddr_t *devaddr, xref2u1_t nwkKey, xref2u1_t artKey);

void LMIC_requestNetworkTime(lmic_request_network_time_cb_t *pCallbackfn, void *pUserData);
int LMIC_getNetworkTimeReference(lmic_time_reference_t *pReference);
void LMIC_requestLinkCheck(lmic_request_link_check_cb_t *pCallbackfn, void *pUserData);

int LMIC_registerRxMessageCb(lmic_rxmessage_cb_t *pRxMessageCb, void *pUserData);
int LMIC_registerEventCb(lmic_event_cb_t *pEventCb, void *pUserData);

int LMIC_findNextChannel(uint16_t *, const uint16_t *, uint16_t, int);

u1_t LMIC_getBatteryLevel(void);
u1_t LMIC_setBatteryLevel(u1_t /* uBattLevel */);

// APIs for client half of compliance.
typedef u1_t lmic_compliance_rx_action_t;

enum lmic_compliance_rx_action_e {
    LMIC_COMPLIANCE_RX_ACTION_PROCESS = 0,  // process this message normally
    LMIC_COMPLIANCE_RX_ACTION_START,        // enter compliance mode, discard this message
    LMIC_COMPLIANCE_RX_ACTION_IGNORE,       // continue in compliance mode, discard this message
    LMIC_COMPLIANCE_RX_ACTION_END           // exit compliance mode, discard this message
};

lmic_compliance_rx_action_t LMIC_complianceRxMessage(u1_t port, const u1_t *pMessage, size_t nMessage);

// APIs for class C support
// We provide stubs so that users don't need to litter their code with #if unless
// they want to.

static inline bit_t LMIC_isConfiguredClassC(void) {
    return LMIC_ENABLE_class_c;
}

#if LMIC_ENABLE_class_c
/// \brief turn class C operation off or on. By default, it's off.
bit_t LMIC_enableClassC(bit_t fOnIfTrue);
#else
static inline bit_t LMIC_enableClassC(bit_t fOnIfTrue) {
    if (fOnIfTrue)
        // class C cannot be turned on in this build;
        return 0;
    else
        // class C cannot be turned on, but the request says "turn it off"
        return 1;
}
#endif // !LMIC_ENABLE_class_c

// Declare onEvent() function, to make sure any definition will have the
// C conventions, even when in a C++ file.
#if LMIC_ENABLE_onEvent
DECL_ON_LMIC_EVENT;
#endif /* LMIC_ENABLE_onEvent */

// Special APIs - for development or testing
// !!!See implementation for caveats!!!

#ifdef __cplusplus
} // extern "C"
#endif

#endif // _lmic_h_
