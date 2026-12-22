/*
 *   Copyright (c) 2021-2026 by Geoffrey Merck F4FXL / KC3FRA
 *
 *   This program is free software; you can redistribute it and/or modify
 *   it under the terms of the GNU General Public License as published by
 *   the Free Software Foundation; either version 2 of the License, or
 *   (at your option) any later version.
 *
 *   This program is distributed in the hope that it will be useful,
 *   but WITHOUT ANY WARRANTY; without even the implied warranty of
 *   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *   GNU General Public License for more details.
 *
 *   You should have received a copy of the GNU General Public License
 *   along with this program; if not, write to the Free Software
 *   Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA.
 */

#include <gtest/gtest.h>

#include "DExtraProtocolHandlerPool.h"

namespace DextraProtocolHandlerPoolTests
{
    class DextraProtocolHandler_getIncomingHandler : public ::testing::Test {
    
    };

    TEST_F(DextraProtocolHandler_getIncomingHandler, successiveCallAlwaysReturnsIncomingHandler)
    {
        CDExtraProtocolHandlerPool pool(DEXTRA_PORT, "127.0.0.1");

        auto handler1 = pool.getIncomingHandler();
        auto handler2 = pool.getIncomingHandler();

        ASSERT_NE(handler1, nullptr) << "The DExtra pool should provide a listening socket.";
        ASSERT_NE(handler2, nullptr) << "A second request should still return a handler.";
        ASSERT_EQ(handler1, handler2) << "Both requests should share the same listening handler.";
        EXPECT_EQ(handler1->getPort(), DEXTRA_PORT) << "The listener should use the configured DExtra port.";
        EXPECT_EQ(handler2->getPort(), DEXTRA_PORT) << "Reusing the listener should preserve the bound port.";

        pool.release(handler1);
    }
}