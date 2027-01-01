/*
 * Copyright (C) 2027 Luc Engelmann LX1IQ
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include <gtest/gtest.h>
#include "DPlusHandler.h"

namespace DPlusExplicitUnlinkTests {

class Callback : public IReflectorCallback {
public:
    unsigned int failed = 0U;
    unsigned int linked = 0U;
    std::string lastCallsign;
    bool lastRecoverable = true;

    bool process(CHeaderData&, DIRECTION, AUDIO_SOURCE) override
    {
        return true;
    }

    bool process(CAMBEData&, DIRECTION, AUDIO_SOURCE) override
    {
        return true;
    }

    CIPAddress getReconnectAddress(
        DSTAR_PROTOCOL, const CIPAddress& current
    ) const override
    {
        return current;
    }

    bool linkFailed(
        DSTAR_PROTOCOL protocol,
        const std::string& callsign,
        bool recoverable
    ) override
    {
        EXPECT_EQ(protocol, DP_DPLUS);
        ++failed;
        lastCallsign = callsign;
        lastRecoverable = recoverable;
        return false;
    }

    void linkRefused(
        DSTAR_PROTOCOL, const std::string&
    ) override {}

    void linkUp(
        DSTAR_PROTOCOL protocol, const std::string&
    ) override
    {
        EXPECT_EQ(protocol, DP_DPLUS);
        ++linked;
    }
};

class DPlusExplicitUnlink : public ::testing::Test {
protected:
    CCacheManager cache;
    CDPlusProtocolHandlerPool pool{DPLUS_PORT, "127.0.0.1"};
    Callback callback;

    const std::string target{"REF032 Z"};
    const CIPEndpoint peer{CIPAddress("127.0.0.1"), 31000U};
    unsigned int localPort = 0U;

    void SetUp() override
    {
        CDPlusHandler::initialise(8U, cache);
        CDPlusHandler::setDPlusProtocolHandlerPool(&pool);
        CDPlusHandler::setCallsign("TEST00 G");
        CDPlusHandler::setDPlusLogin("TEST00");
    }

    void TearDown() override
    {
        CDPlusHandler::finalise();
    }

    void openLink(bool acknowledge)
    {
        CDPlusHandler::link(
            &callback, "TEST00 A", target, peer, localPort
        );

        ASSERT_NE(localPort, 0U);

        if (acknowledge) {
            CConnectData ack(CT_ACK, peer, localPort);
            CDPlusHandler::process(ack);
            ASSERT_EQ(callback.linked, 1U);
        }
    }

    void checkNotification()
    {
        EXPECT_EQ(callback.failed, 1U);
        EXPECT_EQ(callback.lastCallsign, target);
        EXPECT_FALSE(callback.lastRecoverable);
    }
};

TEST_F(DPlusExplicitUnlink, EstablishedLinkNotifiesExactlyOnce)
{
    openLink(true);

    CDPlusHandler::unlink(&callback, target, false);
    checkNotification();

    // A repeated request must not announce again.
    CDPlusHandler::unlink(&callback, target, false);

    // A delayed disconnect ACK must not announce again.
    const unsigned char bytes[] = {5U, 0U, 0x18U, 0U, 0U};
    CConnectData ack;

    ASSERT_TRUE(ack.setDPlusData(
        bytes, sizeof(bytes), peer, localPort
    ));

    CDPlusHandler::process(ack);
    EXPECT_EQ(callback.failed, 1U);
}

TEST_F(DPlusExplicitUnlink, LinkingStateNotifiesExactlyOnce)
{
    openLink(false);

    CDPlusHandler::unlink(&callback, target, false);
    checkNotification();
}

TEST_F(DPlusExplicitUnlink, WrongTargetDoesNotNotify)
{
    openLink(true);

    CDPlusHandler::unlink(&callback, "REF999 Z", false);
    EXPECT_EQ(callback.failed, 0U);
}

TEST_F(DPlusExplicitUnlink, BulkUnlinkDoesNotNotify)
{
    openLink(true);

    CDPlusHandler::unlink(&callback);
    EXPECT_EQ(callback.failed, 0U);
}

}
